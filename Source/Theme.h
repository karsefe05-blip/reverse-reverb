#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// Colours, fonts and the custom look of every control.
namespace Theme
{
    inline const juce::Colour bg0    { 0xff0b0d12 }; // window
    inline const juce::Colour bg1    { 0xff11141b }; // cards
    inline const juce::Colour bg2    { 0xff181c25 }; // inner areas
    inline const juce::Colour bg3    { 0xff232835 }; // controls
    inline const juce::Colour border { 0xff2a303d };
    inline const juce::Colour text   { 0xffeef0f5 };
    inline const juce::Colour dim    { 0xff7d8596 };
    inline const juce::Colour violet { 0xff8b5cf6 };
    inline const juce::Colour cyan   { 0xff22d3ee };
    inline const juce::Colour amber  { 0xfffbbf24 };
    inline const juce::Colour rec    { 0xfff43f5e };
    inline const juce::Colour green  { 0xff34d399 };

    juce::FontOptions font (float size, bool bold = false);
    juce::String tr (const char* utf8);

    // Rounded card with a small caps title.
    void drawCard (juce::Graphics&, juce::Rectangle<int> area, const juce::String& title);

    // Button styles, set with button.getProperties().set ("style", ...).
    inline const juce::Identifier styleId { "style" };
    inline const juce::Identifier glowId  { "glow" };
}

class ReverbLookAndFeel : public juce::LookAndFeel_V4
{
public:
    ReverbLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float startAngle, float endAngle, juce::Slider&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool isHighlighted, bool isDown) override;

    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool isHighlighted, bool isDown) override;

    juce::Label* createSliderTextBox (juce::Slider&) override;
};
