// Offline checks for the processor: recording, per-region settings, render timing,
// and saving/restoring the whole state (including the FLAC recording).
#include "../Source/PluginProcessor.h"
#include <iostream>

namespace
{
    int failures = 0;

    void check (bool ok, const std::string& what)
    {
        std::cout << (ok ? "  OK    " : "  FAIL  ") << what << "\n";
        if (! ok)
            ++failures;
    }

    // A fake host transport.
    struct FakePlayHead : juce::AudioPlayHead
    {
        juce::int64 pos = 0;
        bool playing = true;

        juce::Optional<PositionInfo> getPosition() const override
        {
            PositionInfo info;
            info.setTimeInSamples (pos);
            info.setIsPlaying (playing);
            return info;
        }
    };

    constexpr double sr = 48000.0;
    constexpr int block = 512;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI juceInit;

    FakePlayHead head;
    auto proc = std::make_unique<ReverseReverbProcessor>();
    proc->setPlayHead (&head);
    proc->prepareToPlay (sr, block);

    // --- Record 6 s starting at song position 2 s. Vocal = short click at 3.0 s and a tone at 4.5 s. ---
    std::cout << "Recording\n";
    proc->setRecording (true);

    const juce::int64 songStart = (juce::int64) (2.0 * sr);
    const juce::int64 clickAt   = (juce::int64) (3.0 * sr);
    const juce::int64 toneAt    = (juce::int64) (4.5 * sr);

    juce::AudioBuffer<float> buf (2, block);
    juce::MidiBuffer midi;

    for (head.pos = songStart; head.pos < songStart + (juce::int64) (6.0 * sr); head.pos += block)
    {
        buf.clear();
        for (int i = 0; i < block; ++i)
        {
            const auto t = head.pos + i;
            float s = 0.0f;
            if (t == clickAt) s = 1.0f;
            if (t >= toneAt && t < toneAt + (juce::int64) sr) s = 0.3f * std::sin ((float) t * 0.05f);
            buf.setSample (0, i, s);
            buf.setSample (1, i, s);
        }
        proc->processBlock (buf, midi);
    }

    head.playing = false;
    proc->setRecording (false);

    check (proc->getCaptureStart() == songStart, "capture starts at the song position");
    check (std::abs (proc->getCaptureLength() - (juce::int64) (6.0 * sr)) <= block, "6 s recorded");

    // --- Two regions with different settings. ---
    std::cout << "Regions\n";
    proc->selectRegion (-1);
    proc->addRegion (clickAt, clickAt + (juce::int64) (0.5 * sr));        // region 1 -> default knobs
    proc->selectRegion (0);

    // Region 1: 1.0 s, set through the knobs like the editor does.
    if (auto* p = proc->apvts.getParameter ("length")) p->setValueNotifyingHost (p->convertTo0to1 (1.0f));
    proc->applyKnobsToSelected();

    proc->selectRegion (-1);
    if (auto* p = proc->apvts.getParameter ("length")) p->setValueNotifyingHost (p->convertTo0to1 (2.5f));
    if (auto* p = proc->apvts.getParameter ("tone"))   p->setValueNotifyingHost (p->convertTo0to1 (2000.0f));
    proc->addRegion (toneAt, toneAt + (juce::int64) sr);                   // region 2 -> 2.5 s, 2 kHz
    proc->applyKnobsToSelected();

    check (proc->needsRender(), "needs render before OK");
    proc->renderAll();
    check (! proc->needsRender(), "nothing to render after OK");

    {
        const auto& regions = proc->getRegions();
        check (regions.size() == 2, "2 regions");
        check (std::abs (regions[0].settings.length - 1.0f) < 0.01f, "region 1 keeps its own length (1.0 s)");
        check (std::abs (regions[1].settings.length - 2.5f) < 0.01f, "region 2 has its own length (2.5 s)");
        check (std::abs (regions[1].settings.tone - 2000.0f) < 1.0f, "region 2 has its own tone (2 kHz)");

        // Swell timing: it must end exactly where the vocal starts.
        const auto& r = regions[0];
        check (r.swellStart + r.swell.getNumSamples() == r.start, "swell ends exactly at the vocal start");
        check (std::abs (r.swell.getNumSamples() - (int) (1.0 * sr)) <= 1, "region 1 swell is ~1.0 s long");

        // For a click the swell is the reversed tail: loudest just before the vocal.
        int peakIdx = 0;
        float peak = 0.0f;
        for (int i = 0; i < r.swell.getNumSamples(); ++i)
            if (std::abs (r.swell.getSample (0, i)) > peak) { peak = std::abs (r.swell.getSample (0, i)); peakIdx = i; }
        const double peakBeforeVocalMs = (r.swell.getNumSamples() - peakIdx) / sr * 1000.0;
        std::cout << "        swell peak " << peakBeforeVocalMs << " ms before the vocal\n";
        check (peakBeforeVocalMs < 60.0, "swell rises INTO the vocal (peak within 60 ms of it)");
        check (std::abs (regions[1].swell.getNumSamples() - (int) (2.5 * sr)) <= 1, "region 2 swell is ~2.5 s long");
    }

    // Changing only region 2 must not re-render region 1.
    proc->selectRegion (1);
    if (auto* p = proc->apvts.getParameter ("level")) p->setValueNotifyingHost (p->convertTo0to1 (-12.0f));
    proc->applyKnobsToSelected();
    check (proc->getRegions()[0].needsRender() == false, "region 1 unaffected by region 2's knobs");
    check (proc->getRegions()[1].needsRender() == true, "region 2 marked changed");
    proc->renderAll();

    // Playback: the swell must come out of the plugin right before the vocal.
    {
        head.playing = true;
        const auto& r = proc->getRegions()[0];
        head.pos = r.start - block; // the block just before the vocal
        buf.clear();
        proc->processBlock (buf, midi);
        check (buf.getMagnitude (0, 0, block) > 0.0f, "plugin plays the swell before the vocal");
        head.playing = false;
    }

    // --- Save -> load into a fresh plugin. ---
    std::cout << "Save / load\n";
    juce::MemoryBlock state;
    proc->getStateInformation (state);
    std::cout << "        saved state: " << state.getSize() / 1024 << " KB (6 s recording)\n";

    juce::MemoryBlock state2;
    proc->getStateInformation (state2);
    check (state == state2, "saving twice gives identical data (FLAC cache works)");

    auto loaded = std::make_unique<ReverseReverbProcessor>();
    loaded->setPlayHead (&head);
    loaded->prepareToPlay (sr, block);
    loaded->setStateInformation (state.getData(), (int) state.getSize());

    check (loaded->getCaptureStart() == proc->getCaptureStart(), "recording position restored");
    check (loaded->getCaptureLength() == proc->getCaptureLength(), "recording length restored");

    // FLAC 24-bit: compare samples.
    float maxErr = 0.0f;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < (int) proc->getCaptureLength(); ++i)
            maxErr = juce::jmax (maxErr, std::abs (proc->getCaptureBuffer().getSample (ch, i)
                                                   - loaded->getCaptureBuffer().getSample (ch, i)));
    std::cout << "        max sample error after FLAC: " << maxErr << "\n";
    check (maxErr < 1.0e-6f, "recording restored losslessly (24-bit)");

    check (loaded->getCapturePeak ((int) ((clickAt - songStart) / ReverseReverbProcessor::peakBinSize)) > 0.9f,
           "waveform overview rebuilt");

    const auto& a = proc->getRegions();
    const auto& b = loaded->getRegions();
    check (b.size() == 2, "2 regions restored");
    if (b.size() == 2)
    {
        for (size_t i = 0; i < 2; ++i)
        {
            check (a[i].settings == b[i].settings, "region " + std::to_string (i + 1) + " settings restored");
            check (a[i].swellStart == b[i].swellStart && a[i].swell.getNumSamples() == b[i].swell.getNumSamples(),
                   "region " + std::to_string (i + 1) + " swell re-rendered at the same place");
        }
        check (! loaded->needsRender(), "nothing to render after load");
    }

    // New regions can be made from the restored recording.
    loaded->addRegion (toneAt + (juce::int64) (0.2 * sr), toneAt + (juce::int64) (0.6 * sr));
    check (loaded->getRegions().size() == 3, "new region from the restored recording");

    std::cout << (failures == 0 ? "\nALL PASSED\n" : "\nFAILURES: " + std::to_string (failures) + "\n");
    return failures == 0 ? 0 : 1;
}
