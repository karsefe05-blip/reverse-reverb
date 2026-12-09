#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "SwellRenderer.h"

namespace ParamIDs
{
    static const juce::String length { "length" };
    static const juce::String tone   { "tone" };
    static const juce::String level  { "level" };
    static const juce::String play   { "play" };
}

ReverseReverbProcessor::ReverseReverbProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    lengthParam = apvts.getRawParameterValue (ParamIDs::length);
    toneParam   = apvts.getRawParameterValue (ParamIDs::tone);
    levelParam  = apvts.getRawParameterValue (ParamIDs::level);
    playParam   = apvts.getRawParameterValue (ParamIDs::play);
}

juce::AudioProcessorValueTreeState::ParameterLayout ReverseReverbProcessor::createParameterLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> params;

    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::length, 1 }, "Length",
        NormalisableRange<float> (0.2f, (float) maxLengthSeconds, 0.01f, 0.6f), 1.5f,
        AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return String (v, 2) + " s"; })));

    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::tone, 1 }, "Tone",
        NormalisableRange<float> (500.0f, 16000.0f, 1.0f, 0.3f), 6000.0f,
        AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int)
            {
                return v >= 1000.0f ? String (v / 1000.0f, 1) + " kHz" : String ((int) v) + " Hz";
            })));

    params.push_back (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamIDs::level, 1 }, "Level",
        NormalisableRange<float> (-30.0f, 6.0f, 0.1f), -3.0f,
        AudioParameterFloatAttributes()
            .withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })));

    params.push_back (std::make_unique<AudioParameterBool> (
        ParameterID { ParamIDs::play, 1 }, "Play Swells", true));

    return { params.begin(), params.end() };
}

//==============================================================================
void ReverseReverbProcessor::prepareToPlay (double sampleRate, int)
{
    setLatencySamples (0);

    // Hosts (FL Studio included) may call this again when playback starts.
    // Only a real sample-rate change makes the current recording invalid.
    if (preparedSampleRate > 0.0 && sampleRate != preparedSampleRate)
        recording = false;

    preparedSampleRate = sampleRate;
    lastBlockEnd = -1;
}

bool ReverseReverbProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo())
        return false;
    return layouts.getMainInputChannelSet() == out;
}

//==============================================================================
void ReverseReverbProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    const int numIn  = getTotalNumInputChannels();
    const int numOut = juce::jmin (getTotalNumOutputChannels(), buffer.getNumChannels());
    const int n = buffer.getNumSamples();

    for (int ch = numIn; ch < numOut; ++ch)
        buffer.clear (ch, 0, n);

    // Where is the host's playhead?
    bool playing = false, positionKnown = false;
    juce::int64 pos = 0;

    if (auto* hostPlayHead = getPlayHead())
    {
        if (auto info = hostPlayHead->getPosition())
        {
            playing = info->getIsPlaying();

            if (auto t = info->getTimeInSamples())
            {
                pos = *t;
                positionKnown = true;
            }
            else if (auto secs = info->getTimeInSeconds())
            {
                pos = (juce::int64) std::llround (*secs * getSampleRate());
                positionKnown = true;
            }
        }
    }

    // Fallback: some hosts don't set the "playing" flag reliably. If the position
    // moves forward exactly by one block, the transport is clearly running.
    if (! playing && positionKnown && lastBlockEnd >= 0 && pos == lastBlockEnd && pos > 0)
        playing = true;

    lastBlockEnd = positionKnown ? pos + n : -1;
    hostPlaying = playing;
    if (positionKnown)
        hostPosition = pos;

    if (playing)
        previewing = false; // the host's transport always wins
    else if (previewing.load())
    {
        renderPreview (buffer, n, numOut);
        return;
    }

    if (! playing || ! positionKnown || n == 0)
        return; // dry signal passes through untouched

    // 1) Record the dry input against the timeline (before we add any swell).
    if (recording.load() && numIn > 0 && capturePeaks != nullptr)
    {
        auto start = captureStart.load();
        if (start < 0)
        {
            start = pos;
            captureStart = pos;
        }

        const juce::int64 idx = pos - start;
        const juce::int64 capacity = captureBuffer.getNumSamples();
        const int from = (int) juce::jlimit<juce::int64> (0, n, -idx);
        const int to   = (int) juce::jlimit<juce::int64> (0, n, capacity - idx);

        for (int i = from; i < to; ++i)
        {
            const auto ci = (int) (idx + i);
            float peak = 0.0f;

            for (int ch = 0; ch < 2; ++ch)
            {
                const float s = buffer.getSample (juce::jmin (ch, numIn - 1), i);
                captureBuffer.setSample (ch, ci, s);
                peak = juce::jmax (peak, std::abs (s));
            }

            auto& p = capturePeaks[(size_t) (ci / peakBinSize)];
            if (peak > p.load (std::memory_order_relaxed))
                p.store (peak, std::memory_order_relaxed);
        }

        if (to > from && idx + to > captureLength.load())
            captureLength = idx + to;
    }

    // 2) Mix in every swell that overlaps this block.
    if (playParam->load() > 0.5f)
        mixSwells (buffer, pos, n, numOut);
}

void ReverseReverbProcessor::mixSwells (juce::AudioBuffer<float>& buffer, juce::int64 pos, int n, int numOut)
{
    if (numOut <= 0)
        return;

    const juce::SpinLock::ScopedTryLockType lock (playbackLock);
    if (! lock.isLocked() || playback == nullptr)
        return;

    for (const auto& s : *playback)
    {
        const auto len = (juce::int64) s.audio.getNumSamples();
        const int from = (int) juce::jlimit<juce::int64> (0, n, s.start - pos);
        const int to   = (int) juce::jlimit<juce::int64> (0, n, s.start + len - pos);

        if (to <= from)
            continue;

        const int srcStart = (int) (pos + from - s.start);
        for (int ch = 0; ch < numOut; ++ch)
            buffer.addFrom (ch, from, s.audio, juce::jmin (ch, 1), srcStart, to - from);
    }
}

void ReverseReverbProcessor::renderPreview (juce::AudioBuffer<float>& buffer, int n, int numOut)
{
    const auto pos = previewPos.load();
    const auto cs = captureStart.load();
    const auto clen = captureLength.load();

    // The recorded vocal...
    if (! recording.load() && cs >= 0 && clen > 0)
    {
        const int from = (int) juce::jlimit<juce::int64> (0, n, cs - pos);
        const int to   = (int) juce::jlimit<juce::int64> (0, n, cs + clen - pos);

        if (to > from)
            for (int ch = 0; ch < numOut; ++ch)
                buffer.addFrom (ch, from, captureBuffer, juce::jmin (ch, 1), (int) (pos + from - cs), to - from);
    }

    // ...plus the swells (always audible in preview).
    mixSwells (buffer, pos, n, numOut);

    previewPos = pos + n;
    if (pos + n >= previewEnd.load())
        previewing = false;
}

void ReverseReverbProcessor::startPreview (juce::int64 timelinePos)
{
    if (recording.load())
        return;

    juce::int64 end = 0;
    if (captureStart.load() >= 0)
        end = captureStart.load() + captureLength.load();

    {
        const juce::ScopedLock sl (regionLock);
        for (const auto& r : regions)
            end = juce::jmax (end, r.end);
    }

    previewEnd = end;
    previewPos = timelinePos;
    lastPreviewStart = timelinePos;
    previewing = timelinePos < end;
}

//==============================================================================
void ReverseReverbProcessor::setRecording (bool shouldRecord)
{
    if (shouldRecord == recording.load())
        return;

    if (! shouldRecord)
    {
        recording = false;
        return;
    }

    previewing = false;

    // Allocate here, on the message thread, never on the audio thread.
    const int capacity = (int) (maxCaptureSeconds * getWorkingSampleRate());
    if (captureBuffer.getNumSamples() != capacity)
        captureBuffer.setSize (2, capacity);

    captureBuffer.clear();

    numPeakBins = capacity / peakBinSize + 1;
    capturePeaks.reset (new std::atomic<float>[(size_t) numPeakBins]);
    for (int i = 0; i < numPeakBins; ++i)
        capturePeaks[(size_t) i].store (0.0f);

    captureLength = 0;
    captureStart = -1; // set by the first block played while recording
    captureSampleRate = getWorkingSampleRate();

    {
        const juce::ScopedLock sl (captureCacheLock);
        captureCacheValid = false;
        captureCache.reset();
    }

    recording = true;
}

//==============================================================================
juce::MemoryBlock ReverseReverbProcessor::getEncodedCapture()
{
    const juce::ScopedLock sl (captureCacheLock);

    if (captureCacheValid)
        return captureCache;

    const auto len = captureLength.load();
    if (captureStart.load() < 0 || len <= 0 || captureSampleRate <= 0.0)
        return {};

    // While the host is playing a recording is still being written: don't save a half-state.
    const bool stillRecording = recording.load();
    if (stillRecording && hostPlaying.load())
        return {};

    const auto flacData = encodeFlac (captureBuffer, (int) len, captureSampleRate);
    if (flacData.isEmpty())
        return {};

    if (! stillRecording) // only cache a finished recording
    {
        captureCache = flacData;
        captureCacheValid = true;
    }
    return flacData;
}

juce::MemoryBlock ReverseReverbProcessor::encodeFlac (const juce::AudioBuffer<float>& audio, int numSamples, double sampleRate)
{
    juce::MemoryBlock data;
    {
        std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (data, false);
        juce::FlacAudioFormat flac;
        auto writer = flac.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                        .withSampleRate (sampleRate)
                                                        .withNumChannels (2)
                                                        .withBitsPerSample (24));
        if (writer == nullptr)
            return {};

        writer->writeFromAudioSampleBuffer (audio, 0, numSamples);
    } // writer + stream flushed here
    return data;
}

bool ReverseReverbProcessor::decodeFlac (const juce::MemoryBlock& data, juce::AudioBuffer<float>& dest, int maxSamples, int& numRead)
{
    juce::FlacAudioFormat flac;
    std::unique_ptr<juce::AudioFormatReader> reader (flac.createReaderFor (new juce::MemoryInputStream (data, false), true));
    if (reader == nullptr)
        return false;

    numRead = (int) juce::jmin<juce::int64> (reader->lengthInSamples, maxSamples);
    if (dest.getNumChannels() != 2 || dest.getNumSamples() < numRead)
        dest.setSize (2, numRead);
    dest.clear();
    return reader->read (&dest, 0, numRead, 0, true, true);
}

void ReverseReverbProcessor::loadEncodedCapture (const juce::MemoryBlock& flacData, juce::int64 start, double sampleRate)
{
    if (sampleRate <= 0.0)
        return;

    previewing = false;
    recording = false;

    const int capacity = (int) (maxCaptureSeconds * sampleRate);
    if (captureBuffer.getNumSamples() != capacity || captureBuffer.getNumChannels() != 2)
        captureBuffer.setSize (2, capacity);

    int len = 0;
    if (! decodeFlac (flacData, captureBuffer, capacity, len))
    {
        captureLength = 0;
        captureStart = -1;
        return;
    }

    // Rebuild the waveform overview.
    numPeakBins = capacity / peakBinSize + 1;
    capturePeaks.reset (new std::atomic<float>[(size_t) numPeakBins]);
    for (int b = 0; b < numPeakBins; ++b)
    {
        const int from = b * peakBinSize;
        const int count = juce::jmin (peakBinSize, len - from);
        float peak = 0.0f;
        if (count > 0)
            for (int ch = 0; ch < 2; ++ch)
                peak = juce::jmax (peak, captureBuffer.getMagnitude (ch, from, count));
        capturePeaks[(size_t) b].store (peak);
    }

    captureSampleRate = sampleRate;
    captureLength = len;
    captureStart = start;

    const juce::ScopedLock sl (captureCacheLock);
    captureCache = flacData;
    captureCacheValid = true;
}

float ReverseReverbProcessor::getCapturePeak (int bin) const
{
    if (capturePeaks == nullptr || bin < 0 || bin >= numPeakBins)
        return 0.0f;
    return capturePeaks[(size_t) bin].load (std::memory_order_relaxed);
}

//==============================================================================
void ReverseReverbProcessor::selectRegion (int index)
{
    std::optional<SwellRegion::Settings> settings;
    {
        const juce::ScopedLock sl (regionLock);
        selectedRegion = juce::isPositiveAndBelow (index, (int) regions.size()) ? index : -1;
        if (selectedRegion >= 0)
            settings = regions[(size_t) selectedRegion].settings;
    }

    // The knobs jump to the selected region's own settings.
    if (settings)
        setKnobs (*settings);
}

SwellRegion::Settings ReverseReverbProcessor::getKnobSettings() const
{
    return { lengthParam->load(), toneParam->load(), levelParam->load() };
}

void ReverseReverbProcessor::setKnobs (const SwellRegion::Settings& s)
{
    auto set = [this] (const juce::String& id, float value)
    {
        if (auto* p = apvts.getParameter (id))
            p->setValueNotifyingHost (p->convertTo0to1 (value));
    };

    set (ParamIDs::length, s.length);
    set (ParamIDs::tone, s.tone);
    set (ParamIDs::level, s.level);
}

void ReverseReverbProcessor::applyKnobsToSelected()
{
    const auto k = getKnobSettings();
    const juce::ScopedLock sl (regionLock);

    if (! juce::isPositiveAndBelow (selectedRegion, (int) regions.size()))
        return;

    // Tolerances: parameter values are quantised, don't flag tiny rounding as a change.
    auto& s = regions[(size_t) selectedRegion].settings;
    if (std::abs (s.length - k.length) > 0.005f) s.length = k.length;
    if (std::abs (s.tone   - k.tone)   > 0.5f)   s.tone   = k.tone;
    if (std::abs (s.level  - k.level)  > 0.05f)  s.level  = k.level;
}

void ReverseReverbProcessor::applyKnobsToAll()
{
    const auto k = getKnobSettings();
    const juce::ScopedLock sl (regionLock);
    for (auto& r : regions)
        r.settings = k;
}

void ReverseReverbProcessor::addRegion (juce::int64 a, juce::int64 b)
{
    const auto cs = captureStart.load();
    const auto clen = captureLength.load();

    if (recording.load() || cs < 0 || clen <= 0)
        return;

    if (b < a)
        std::swap (a, b);

    a = juce::jlimit (cs, cs + clen, a);
    b = juce::jlimit (cs, cs + clen, b);
    if (b - a < 16)
        return;

    const double sr = getWorkingSampleRate();

    SwellRegion r;
    r.start = a;
    r.end = b;
    r.sampleRate = sr;
    r.settings = getKnobSettings(); // new regions start from the current knobs

    // Only the first maxLength seconds of the vocal can affect the swell.
    const int count = (int) juce::jmin<juce::int64> (b - a, (juce::int64) std::ceil (maxLengthSeconds * sr) + 1);
    r.vocal.setSize (2, count);
    for (int ch = 0; ch < 2; ++ch)
        r.vocal.copyFrom (ch, 0, captureBuffer, ch, (int) (a - cs), count);

    const juce::ScopedLock sl (regionLock);
    auto it = std::find_if (regions.begin(), regions.end(), [a] (const SwellRegion& x) { return x.start > a; });
    selectedRegion = (int) std::distance (regions.begin(), regions.insert (it, std::move (r)));
}

void ReverseReverbProcessor::removeRegion (int index)
{
    {
        const juce::ScopedLock sl (regionLock);
        if (! juce::isPositiveAndBelow (index, (int) regions.size()))
            return;

        regions.erase (regions.begin() + index);
        selectedRegion = -1;
    }
    rebuildPlaybackSet();
}

void ReverseReverbProcessor::clearRegions()
{
    {
        const juce::ScopedLock sl (regionLock);
        regions.clear();
        selectedRegion = -1;
    }
    rebuildPlaybackSet();
}

//==============================================================================
void ReverseReverbProcessor::renderAll()
{
    {
        const juce::ScopedLock sl (regionLock);

        for (auto& r : regions)
        {
            if (! r.needsRender())
                continue; // unchanged regions keep their swell

            const auto& s = r.settings;
            const auto tail = SwellRenderer::makeReverbTail (r.sampleRate, (int) std::round (s.length * r.sampleRate), s.tone);

            r.swell = SwellRenderer::renderPreverb (r.vocal, tail, r.sampleRate, juce::Decibels::decibelsToGain (s.level));
            r.swellStart = r.start - r.swell.getNumSamples();
            r.rendered = s;
        }
    }

    rebuildPlaybackSet();
}

bool ReverseReverbProcessor::needsRender() const
{
    const juce::ScopedLock sl (regionLock);
    return std::any_of (regions.begin(), regions.end(), [] (const SwellRegion& r) { return r.needsRender(); });
}

void ReverseReverbProcessor::rebuildPlaybackSet()
{
    auto set = std::make_unique<PlaybackSet>();

    {
        const juce::ScopedLock sl (regionLock);
        for (const auto& r : regions)
            if (r.swell.getNumSamples() > 0)
                set->push_back ({ r.swellStart, r.swell });
    }

    {
        const juce::SpinLock::ScopedLockType sl (playbackLock);
        std::swap (playback, set);
    }
    // The old set is freed here, on this thread, not on the audio thread.
}

//==============================================================================
juce::File ReverseReverbProcessor::getExportFolder()
{
    auto folder = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory)
                      .getChildFile ("Reverse Reverb Exports");
    folder.createDirectory();
    return folder;
}

bool ReverseReverbProcessor::writeWav (const juce::File& file, const juce::AudioBuffer<float>& audio, double sampleRate)
{
    file.deleteFile();

    auto fileStream = std::make_unique<juce::FileOutputStream> (file);
    if (! fileStream->openedOk())
        return false;

    std::unique_ptr<juce::OutputStream> stream (fileStream.release());
    juce::WavAudioFormat wav;

    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                   .withSampleRate (sampleRate)
                                                   .withNumChannels (2)
                                                   .withBitsPerSample (24));

    return writer != nullptr && writer->writeFromAudioSampleBuffer (audio, 0, audio.getNumSamples());
}

juce::File ReverseReverbProcessor::exportRegion (int index)
{
    const juce::ScopedLock sl (regionLock);

    if (! juce::isPositiveAndBelow (index, (int) regions.size()))
        return {};

    const auto& r = regions[(size_t) index];
    if (r.swell.getNumSamples() == 0)
        return {};

    const auto stamp = juce::Time::getCurrentTime().formatted ("%H%M%S");
    const auto file = getExportFolder().getChildFile ("ReverseSwell_starts_at_"
                                                      + juce::String ((double) r.swellStart / r.sampleRate, 3)
                                                      + "s_" + stamp + ".wav");

    return writeWav (file, r.swell, r.sampleRate) ? file : juce::File();
}

juce::File ReverseReverbProcessor::exportAllFromSongStart()
{
    const juce::ScopedLock sl (regionLock);

    juce::int64 end = 0;
    double sr = 0.0;

    for (const auto& r : regions)
        if (r.swell.getNumSamples() > 0)
        {
            end = juce::jmax (end, r.swellStart + r.swell.getNumSamples());
            sr = r.sampleRate;
        }

    if (end <= 0 || sr <= 0.0 || end > (juce::int64) (30.0 * 60.0 * sr))
        return {};

    // One file that starts at song position 0: drop it at the very start of the song
    // and every swell lands exactly in front of its vocal.
    juce::AudioBuffer<float> all (2, (int) end);
    all.clear();

    for (const auto& r : regions)
    {
        if (r.swell.getNumSamples() == 0 || r.sampleRate != sr)
            continue;

        const int skip = (int) juce::jmax<juce::int64> (0, -r.swellStart); // part before song start
        const int count = r.swell.getNumSamples() - skip;
        if (count <= 0)
            continue;

        for (int ch = 0; ch < 2; ++ch)
            all.addFrom (ch, (int) (r.swellStart + skip), r.swell, ch, skip, count);
    }

    const auto stamp = juce::Time::getCurrentTime().formatted ("%H%M%S");
    const auto file = getExportFolder().getChildFile ("ReverseSwells_ALL_place_at_song_start_" + stamp + ".wav");

    return writeWav (file, all, sr) ? file : juce::File();
}

//==============================================================================
// Saved with the DAW project: knob values, every selection (vocal snippet + its own settings)
// and the whole recording as FLAC, so everything comes back when the project is reopened.
void ReverseReverbProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    juce::ValueTree regionsTree ("Regions");

    {
        const juce::ScopedLock sl (regionLock);

        for (const auto& r : regions)
        {
            juce::ValueTree t ("Region");
            t.setProperty ("start", r.start, nullptr);
            t.setProperty ("end", r.end, nullptr);
            t.setProperty ("sampleRate", r.sampleRate, nullptr);
            t.setProperty ("vocalFlac", encodeFlac (r.vocal, r.vocal.getNumSamples(), r.sampleRate), nullptr);
            t.setProperty ("length", r.settings.length, nullptr);
            t.setProperty ("tone", r.settings.tone, nullptr);
            t.setProperty ("level", r.settings.level, nullptr);
            regionsTree.appendChild (t, nullptr);
        }
    }

    state.appendChild (regionsTree, nullptr);

    const auto flac = getEncodedCapture();
    if (flac.getSize() > 0)
    {
        juce::ValueTree capture ("Capture");
        capture.setProperty ("start", captureStart.load(), nullptr);
        capture.setProperty ("sampleRate", captureSampleRate, nullptr);
        capture.setProperty ("flac", flac, nullptr);
        state.appendChild (capture, nullptr);
    }

    juce::MemoryOutputStream out (destData, false);
    state.writeToStream (out);
}

void ReverseReverbProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto tree = juce::ValueTree::readFromData (data, (size_t) sizeInBytes);
    if (! tree.isValid() || ! tree.hasType (apvts.state.getType()))
        return;

    auto regionsTree = tree.getChildWithName ("Regions");
    auto captureTree = tree.getChildWithName ("Capture");
    tree.removeChild (regionsTree, nullptr);
    tree.removeChild (captureTree, nullptr);
    apvts.replaceState (tree);

    if (captureTree.isValid())
        if (const auto* flac = captureTree["flac"].getBinaryData())
            loadEncodedCapture (*flac, (juce::int64) captureTree["start"], (double) captureTree["sampleRate"]);

    {
        const juce::ScopedLock sl (regionLock);
        regions.clear();
        selectedRegion = -1;

        for (const auto& t : regionsTree)
        {
            SwellRegion r;
            r.start = (juce::int64) t["start"];
            r.end = (juce::int64) t["end"];
            r.sampleRate = t["sampleRate"];
            r.settings.length = t.getProperty ("length", r.settings.length);
            r.settings.tone   = t.getProperty ("tone",   r.settings.tone);
            r.settings.level  = t.getProperty ("level",  r.settings.level);

            const int maxSamples = (int) std::ceil (maxLengthSeconds * juce::jmax (1.0, r.sampleRate)) + 1;

            if (const auto* flac = t["vocalFlac"].getBinaryData())
            {
                int count = 0;
                if (! decodeFlac (*flac, r.vocal, maxSamples, count) || count <= 0)
                    continue;
                r.vocal.setSize (2, count, true);
            }
            else if (const auto* raw = t["vocal"].getBinaryData()) // projects saved by older versions
            {
                const int count = t["numSamples"];
                if (count <= 0 || raw->getSize() < (size_t) count * 2 * sizeof (float))
                    continue;

                r.vocal.setSize (2, count);
                const auto* src = static_cast<const float*> (raw->getData());
                for (int ch = 0; ch < 2; ++ch)
                    r.vocal.copyFrom (ch, 0, src + ch * count, count);
            }
            else
                continue;

            regions.push_back (std::move (r));
        }
    }

    renderAll();
}

//==============================================================================
juce::AudioProcessorEditor* ReverseReverbProcessor::createEditor()
{
    return new ReverseReverbEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ReverseReverbProcessor();
}
