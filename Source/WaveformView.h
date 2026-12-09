#pragma once

#include "PluginProcessor.h"

// Shows the recorded vocal, the selected regions and the rendered swells.
//   drag            -> new selection
//   click           -> select a region
//   right-click/Del -> delete a region
//   wheel           -> zoom, shift+wheel -> scroll, double-click -> fit everything
//   click on ruler  -> preview from there (Space: play/stop)
class WaveformView : public juce::Component
{
public:
    explicit WaveformView (ReverseReverbProcessor&);

    void update(); // call regularly from a timer
    void paint (juce::Graphics&) override;

    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    double xToTime (float x) const;
    float timeToX (double t) const;
    int regionAt (double t) const;
    void fitToContent();
    void drawTimeGrid (juce::Graphics&, juce::Rectangle<int>) const;
    void drawCapture (juce::Graphics&, juce::Rectangle<int>) const;
    void drawRegions (juce::Graphics&, juce::Rectangle<int>) const;

    ReverseReverbProcessor& proc;

    double viewStart = 0.0, viewEnd = 48000.0 * 10.0; // host timeline samples
    bool userZoomed = false;

    bool selecting = false;
    double selA = 0.0, selB = 0.0;

    static constexpr int rulerHeight = 20;
    bool scrubbing = false; // dragging on the ruler

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WaveformView)
};
