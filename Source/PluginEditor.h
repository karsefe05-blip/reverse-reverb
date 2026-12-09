#pragma once

#include "PluginProcessor.h"
#include "WaveformView.h"
#include "Theme.h"

// A button you can also drag: dragging it out drops a WAV file into the DAW.
class DragFileButton : public juce::TextButton
{
public:
    std::function<juce::File()> makeFile;

    void mouseDrag (const juce::MouseEvent& e) override;
    void mouseUp (const juce::MouseEvent& e) override;

    bool wasDragged() const { return dragStarted; }

private:
    bool dragStarted = false;
};

// Rounded "pill" with a coloured dot, used for the status line.
class StatusPill : public juce::Component
{
public:
    void set (const juce::String& newText, juce::Colour newColour);
    void paint (juce::Graphics&) override;

private:
    juce::String text;
    juce::Colour colour { Theme::dim };
};

class ReverseReverbEditor : public juce::AudioProcessorEditor,
                            private juce::Timer
{
public:
    explicit ReverseReverbEditor (ReverseReverbProcessor&);
    ~ReverseReverbEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void exportAndReveal (bool all);

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    ReverbLookAndFeel lookAndFeel;
    ReverseReverbProcessor& reverbProcessor;

    WaveformView waveform;
    StatusPill status;
    juce::Label hintLabel;
    juce::TextButton recButton, previewButton, okButton, deleteButton, clearButton, applyAllButton;
    juce::String swellCardTitle { "SWELL" };
    juce::ToggleButton playToggle;
    DragFileButton dragSelectedButton, dragAllButton;
    std::array<Knob, 3> knobs;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> playAttachment;

    juce::Rectangle<int> swellCard, actionCard;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ReverseReverbEditor)
};
