#include "SwellRenderer.h"

namespace SwellRenderer
{

juce::AudioBuffer<float> makeReverbTail (double sampleRate, int lengthSamples, float toneHz)
{
    const int L = juce::jmax (2, lengthSamples);
    const int fadeSamples = juce::jmax (1, (int) (0.003 * sampleRate));

    juce::AudioBuffer<float> tail (2, L);
    juce::Random rng (0x5EED); // fixed seed: same settings always give the same sound

    for (int ch = 0; ch < 2; ++ch)
    {
        auto* f = tail.getWritePointer (ch);
        float lp = 0.0f;
        double energy = 0.0;

        for (int k = 0; k < L; ++k)
        {
            const float t = (float) k / (float) L;

            // Highs die out faster than lows, like a real room.
            const float cutoff = juce::jlimit (200.0f, (float) (0.45 * sampleRate), toneHz * (1.0f - 0.75f * t));
            const float a = 1.0f - std::exp (-juce::MathConstants<float>::twoPi * cutoff / (float) sampleRate);

            lp += a * ((rng.nextFloat() * 2.0f - 1.0f) - lp);

            const float env    = std::exp (-6.9078f * t); // -60 dB at the end
            const float fadeIn = k < fadeSamples ? (float) k / (float) fadeSamples : 1.0f;

            f[k] = lp * env * fadeIn;
            energy += (double) f[k] * f[k];
        }

        if (energy > 0.0)
            tail.applyGain (ch, 0, L, (float) (1.0 / std::sqrt (energy)));
    }

    return tail;
}

juce::AudioBuffer<float> renderPreverb (const juce::AudioBuffer<float>& vocal,
                                        const juce::AudioBuffer<float>& tail,
                                        double sampleRate,
                                        float gain)
{
    const int L = tail.getNumSamples();
    const int outLen = L - 1;

    // Only the first L samples of the vocal can reach back into the swell.
    const int M = juce::jmin (vocal.getNumSamples(), L);

    juce::AudioBuffer<float> out (2, juce::jmax (0, outLen));
    out.clear();

    if (M <= 0 || outLen <= 0 || vocal.getNumChannels() == 0)
        return out;

    // Linear convolution of reverse(vocal) with tail, done with one big FFT.
    const int convLen = M + L - 1;
    int order = 1;
    while ((1 << order) < convLen)
        ++order;

    const int size = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> a ((size_t) size * 2), b ((size_t) size * 2);

    for (int ch = 0; ch < 2; ++ch)
    {
        const float* x = vocal.getReadPointer (juce::jmin (ch, vocal.getNumChannels() - 1));
        const float* f = tail.getReadPointer (juce::jmin (ch, tail.getNumChannels() - 1));

        std::fill (a.begin(), a.end(), 0.0f);
        std::fill (b.begin(), b.end(), 0.0f);

        for (int j = 0; j < M; ++j)
            a[(size_t) j] = x[M - 1 - j];          // reversed vocal

        std::copy (f, f + L, b.begin());

        fft.performRealOnlyForwardTransform (a.data());
        fft.performRealOnlyForwardTransform (b.data());

        for (int k = 0; k <= size / 2; ++k)        // complex multiply (interleaved re, im)
        {
            const float ar = a[(size_t) (2 * k)], ai = a[(size_t) (2 * k + 1)];
            const float br = b[(size_t) (2 * k)], bi = b[(size_t) (2 * k + 1)];
            a[(size_t) (2 * k)]     = ar * br - ai * bi;
            a[(size_t) (2 * k + 1)] = ar * bi + ai * br;
        }

        fft.performRealOnlyInverseTransform (a.data()); // JUCE already scales by 1/size

        // Reverse back. Index i of the swell is time (i - outLen) relative to the vocal start.
        auto* o = out.getWritePointer (ch);
        for (int i = 0; i < outLen; ++i)
            o[i] = a[(size_t) (M + L - 2 - i)] * gain;
    }

    // Tiny fade where the swell meets the vocal, to avoid a click.
    const int fade = juce::jmin (outLen, juce::jmax (1, (int) (0.005 * sampleRate)));
    out.applyGainRamp (outLen - fade, fade, 1.0f, 0.0f);

    return out;
}

} // namespace SwellRenderer
