#pragma once

#include <juce_dsp/juce_dsp.h>

// Offline (non-realtime) maths for the reverse reverb.
//
// The studio trick is: reverse the vocal, add reverb, reverse the result back.
// That equals y(t) = sum_k vocal(t + k) * tail(k): every sample "looks ahead" into the vocal.
// We only keep the part BEFORE the vocal starts (t < 0): that is the swell that rises
// into the first word.
namespace SwellRenderer
{
    // A normal (forward) reverb tail: decaying filtered noise, 2 channels,
    // each channel scaled to unit energy.
    juce::AudioBuffer<float> makeReverbTail (double sampleRate, int lengthSamples, float toneHz);

    // Returns the reverse-reverb swell for a vocal snippet (stereo).
    // Length is tail.getNumSamples() - 1. Its last sample sits one sample before
    // the vocal's first sample, so: swellStart = vocalStart - result.getNumSamples().
    juce::AudioBuffer<float> renderPreverb (const juce::AudioBuffer<float>& vocal,
                                            const juce::AudioBuffer<float>& tail,
                                            double sampleRate,
                                            float gain);
}
