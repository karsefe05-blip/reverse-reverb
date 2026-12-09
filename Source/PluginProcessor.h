#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_dsp/juce_dsp.h>

// One vocal selection and the reverse-reverb swell made from it.
// All positions are in host timeline samples (sample 0 = song start in FL Studio).
struct SwellRegion
{
    juce::int64 start = 0, end = 0;     // the selected vocal part
    double sampleRate = 44100.0;
    juce::AudioBuffer<float> vocal;     // copy of the first part of the selection (stereo)
    juce::AudioBuffer<float> swell;     // rendered swell (stereo); empty = not rendered yet
    juce::int64 swellStart = 0;         // where the swell begins; it ends at `start`

    // This region's own settings, and the ones its current swell was rendered with.
    struct Settings
    {
        float length = 1.5f, tone = 6000.0f, level = -3.0f;
        bool operator== (const Settings&) const = default;
    };
    Settings settings, rendered { -1.0f, -1.0f, -1000.0f };

    bool needsRender() const { return swell.getNumSamples() == 0 || ! (settings == rendered); }
};

// Workflow:
//  1. REC: while the host plays, the plugin records its input against the timeline.
//  2. The user drags over the waveform to select vocal parts (any number).
//  3. OK renders a reverse-reverb swell for every selection.
//  4. While the host plays, each swell is mixed into the output right before its vocal.
//     Because the vocal was recorded beforehand, this needs no latency at all.
//  5. Optionally the swells are dragged out as WAV files into the DAW.
class ReverseReverbProcessor : public juce::AudioProcessor
{
public:
    ReverseReverbProcessor();
    ~ReverseReverbProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static constexpr double maxLengthSeconds  = 3.0;   // longest swell
    static constexpr double maxCaptureSeconds = 300.0; // 5 minutes of recording
    static constexpr int    peakBinSize       = 256;   // samples per waveform overview point

    juce::AudioProcessorValueTreeState apvts;

    //==============================================================================
    // Recording. Call from the message thread.
    void setRecording (bool shouldRecord);
    bool isRecording() const                      { return recording.load(); }
    juce::int64 getCaptureStart() const           { return captureStart.load(); }  // -1 = nothing recorded
    juce::int64 getCaptureLength() const          { return captureLength.load(); }
    float getCapturePeak (int bin) const;
    const juce::AudioBuffer<float>& getCaptureBuffer() const { return captureBuffer; }

    juce::int64 getHostPosition() const           { return hostPosition.load(); }
    bool isHostPlaying() const                    { return hostPlaying.load(); }

    // Preview: while the host is stopped, the plugin plays its own recording + swells
    // from any point (a plugin cannot move the host's playhead, so this is our own transport).
    void startPreview (juce::int64 timelinePos);
    void stopPreview()                            { previewing = false; }
    bool isPreviewing() const                     { return previewing.load(); }
    juce::int64 getPreviewPosition() const        { return previewPos.load(); }
    juce::int64 getLastPreviewStart() const       { return lastPreviewStart; }

    double getWorkingSampleRate() const           { return getSampleRate() > 0.0 ? getSampleRate() : 48000.0; }

    //==============================================================================
    // Regions. Message thread only; hold getRegionLock() while reading getRegions().
    const juce::CriticalSection& getRegionLock() const { return regionLock; }
    const std::vector<SwellRegion>& getRegions() const { return regions; }
    int getSelectedRegion() const                 { return selectedRegion; }
    void selectRegion (int index);
    void addRegion (juce::int64 timelineStart, juce::int64 timelineEnd);
    void removeRegion (int index);
    void clearRegions();

    void renderAll();          // the "OK" button: renders every region whose settings changed
    bool needsRender() const;

    // Knobs <-> regions. With a region selected the knobs edit that region only;
    // with nothing selected they set the defaults for new regions.
    void applyKnobsToSelected();   // call regularly (editor timer)
    void applyKnobsToAll();

    // WAV export (to Documents\Reverse Reverb Exports). Return a non-existent File on failure.
    juce::File exportRegion (int index);
    juce::File exportAllFromSongStart();

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    void rebuildPlaybackSet();
    void mixSwells (juce::AudioBuffer<float>&, juce::int64 pos, int numSamples, int numOut);
    void renderPreview (juce::AudioBuffer<float>&, int numSamples, int numOut);
    static juce::File getExportFolder();
    static bool writeWav (const juce::File&, const juce::AudioBuffer<float>&, double sampleRate);

    SwellRegion::Settings getKnobSettings() const;
    void setKnobs (const SwellRegion::Settings&);

    // Lossless 24-bit FLAC, used for everything saved in the project.
    static juce::MemoryBlock encodeFlac (const juce::AudioBuffer<float>&, int numSamples, double sampleRate);
    static bool decodeFlac (const juce::MemoryBlock&, juce::AudioBuffer<float>& dest, int maxSamples, int& numRead);

    // Recording <-> project (FLAC, cached so saving stays fast).
    juce::MemoryBlock getEncodedCapture();
    void loadEncodedCapture (const juce::MemoryBlock& flac, juce::int64 start, double sampleRate);

    std::atomic<float>* lengthParam = nullptr;
    std::atomic<float>* toneParam   = nullptr;
    std::atomic<float>* levelParam  = nullptr;
    std::atomic<float>* playParam   = nullptr;

    // --- recording (written by the audio thread while `recording` is true) ---
    juce::AudioBuffer<float> captureBuffer;
    std::unique_ptr<std::atomic<float>[]> capturePeaks;
    int numPeakBins = 0;
    std::atomic<bool> recording { false };
    std::atomic<juce::int64> captureStart { -1 }, captureLength { 0 };

    std::atomic<juce::int64> hostPosition { 0 };
    std::atomic<bool> hostPlaying { false };

    juce::int64 lastBlockEnd = -1; // audio thread only: to detect a moving playhead

    std::atomic<bool> previewing { false };
    std::atomic<juce::int64> previewPos { 0 }, previewEnd { 0 };
    juce::int64 lastPreviewStart = 0;
    double preparedSampleRate = 0.0;

    // --- regions (message thread) ---
    juce::CriticalSection regionLock;
    std::vector<SwellRegion> regions;
    int selectedRegion = -1;

    juce::CriticalSection captureCacheLock;
    juce::MemoryBlock captureCache;    // FLAC of the current recording
    bool captureCacheValid = false;
    double captureSampleRate = 0.0;

    // --- what the audio thread plays; swapped under a spin lock, freed on the message thread ---
    struct PlaybackSwell
    {
        juce::int64 start = 0;
        juce::AudioBuffer<float> audio;
    };
    using PlaybackSet = std::vector<PlaybackSwell>;
    std::unique_ptr<PlaybackSet> playback;
    juce::SpinLock playbackLock;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReverseReverbProcessor)
};
