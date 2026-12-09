#include "Theme.h"

namespace Theme
{
    juce::FontOptions font (float size, bool bold)
    {
       #if JUCE_WINDOWS
        const juce::String name ("Segoe UI");
       #else
        const auto name = juce::Font::getDefaultSansSerifFontName(); // system font on macOS
       #endif
        return juce::FontOptions (name, size, bold ? juce::Font::bold : juce::Font::plain);
    }

    juce::String tr (const char* utf8)
    {
        return juce::String::fromUTF8 (utf8);
    }

    void drawCard (juce::Graphics& g, juce::Rectangle<int> area, const juce::String& title)
    {
        const auto r = area.toFloat();

        g.setGradientFill (juce::ColourGradient (bg1.brighter (0.04f), 0.0f, r.getY(),
                                                 bg1, 0.0f, r.getBottom(), false));
        g.fillRoundedRectangle (r, 12.0f);

        g.setColour (border);
        g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);

        if (title.isNotEmpty())
        {
            g.setColour (dim);
            g.setFont (font (11.0f, true).withKerningFactor (0.12f));
            g.drawText (title, area.reduced (16, 10).removeFromTop (14), juce::Justification::centredLeft);
        }
    }
}

//==============================================================================
ReverbLookAndFeel::ReverbLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, Theme::bg0);
    setColour (juce::TextButton::textColourOffId, Theme::text);
    setColour (juce::TextButton::textColourOnId, Theme::text);
    setColour (juce::Label::textColourId, Theme::text);
    setColour (juce::Slider::textBoxTextColourId, Theme::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::TooltipWindow::backgroundColourId, Theme::bg3);
    setColour (juce::TooltipWindow::textColourId, Theme::text);
}

void ReverbLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                          float sliderPos, float startAngle, float endAngle, juce::Slider&)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (6.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto c = bounds.getCentre();
    const float angle = startAngle + sliderPos * (endAngle - startAngle);

    const float trackW = juce::jmax (4.0f, radius * 0.11f);
    const float arcR = radius - trackW * 0.5f;
    const juce::PathStrokeType stroke (trackW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    // Track.
    juce::Path track;
    track.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
    g.setColour (Theme::bg3);
    g.strokePath (track, stroke);

    // Value arc with a soft glow.
    if (sliderPos > 0.001f)
    {
        juce::Path value;
        value.addCentredArc (c.x, c.y, arcR, arcR, 0.0f, startAngle, angle, true);

        const juce::ColourGradient grad (Theme::violet, c.x - radius, c.y + radius,
                                         Theme::cyan,   c.x + radius, c.y - radius, false);
        g.setGradientFill (grad);
        g.setOpacity (0.16f);
        g.strokePath (value, juce::PathStrokeType (trackW * 2.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setOpacity (1.0f);
        g.strokePath (value, stroke);
    }

    // Body.
    const float bodyR = radius * 0.64f;
    const auto body = juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (c);

    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (body.translated (0.0f, 3.0f).expanded (1.5f));

    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2c313d), c.x, body.getY(),
                                             juce::Colour (0xff14171e), c.x, body.getBottom(), false));
    g.fillEllipse (body);

    g.setColour (Theme::border.brighter (0.35f));
    g.drawEllipse (body.reduced (0.5f), 1.0f);

    // Pointer.
    const float pw = juce::jmax (2.5f, radius * 0.06f);
    juce::Path pointer;
    pointer.addRoundedRectangle (-pw * 0.5f, -bodyR * 0.82f, pw, bodyR * 0.42f, pw * 0.5f);
    g.setColour (Theme::text);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
}

void ReverbLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                              bool isHighlighted, bool isDown)
{
    const auto r = button.getLocalBounds().toFloat().reduced (1.0f);
    const float corner = 8.0f;
    const auto style = button.getProperties()[Theme::styleId].toString();
    const float alpha = button.isEnabled() ? 1.0f : 0.35f;

    auto fillSolid = [&] (juce::Colour c)
    {
        if (isDown)               c = c.darker (0.2f);
        else if (isHighlighted)   c = c.brighter (0.12f);
        g.setColour (c.withMultipliedAlpha (alpha));
        g.fillRoundedRectangle (r, corner);
    };

    if (style == "primary")
    {
        if ((bool) button.getProperties()[Theme::glowId] && button.isEnabled())
            for (int i = 3; i >= 1; --i)
            {
                g.setColour (Theme::violet.withAlpha (0.07f));
                g.fillRoundedRectangle (r.expanded ((float) i * 1.5f), corner + (float) i);
            }

        g.setGradientFill (juce::ColourGradient (Theme::violet, r.getX(), r.getY(),
                                                 Theme::cyan.darker (0.15f), r.getRight(), r.getBottom(), false));
        g.setOpacity (alpha);
        g.fillRoundedRectangle (r, corner);
        g.setOpacity (1.0f);

        if (isHighlighted || isDown)
        {
            g.setColour (isDown ? juce::Colours::black.withAlpha (0.15f) : juce::Colours::white.withAlpha (0.08f));
            g.fillRoundedRectangle (r, corner);
        }
        return;
    }

    if (style == "danger")  { fillSolid (Theme::rec);                 return; }
    if (style == "success") { fillSolid (Theme::green.darker (0.35f)); return; }

    fillSolid (Theme::bg3);
    g.setColour (Theme::border.brighter (isHighlighted ? 0.3f : 0.1f).withMultipliedAlpha (alpha));
    g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);
}

juce::Font ReverbLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return juce::Font (Theme::font (juce::jmin (14.0f, (float) buttonHeight * 0.42f), true));
}

void ReverbLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool isHighlighted, bool)
{
    const bool on = button.getToggleState();
    const auto bounds = button.getLocalBounds().toFloat();

    // Switch.
    const auto sw = juce::Rectangle<float> (38.0f, 20.0f).withCentre ({ bounds.getX() + 19.0f, bounds.getCentreY() });

    if (on)
        g.setGradientFill (juce::ColourGradient (Theme::violet, sw.getX(), 0.0f, Theme::cyan, sw.getRight(), 0.0f, false));
    else
        g.setColour (Theme::bg3.brighter (isHighlighted ? 0.1f : 0.0f));

    g.fillRoundedRectangle (sw, sw.getHeight() * 0.5f);

    const float d = sw.getHeight() - 6.0f;
    const auto knob = juce::Rectangle<float> (d, d).withCentre ({ on ? sw.getRight() - 3.0f - d * 0.5f
                                                                     : sw.getX() + 3.0f + d * 0.5f,
                                                                  sw.getCentreY() });
    g.setColour (on ? juce::Colours::white : Theme::dim);
    g.fillEllipse (knob);

    // Label.
    g.setColour (on ? Theme::text : Theme::dim);
    g.setFont (Theme::font (13.5f));
    g.drawText (button.getButtonText(), bounds.withTrimmedLeft (50.0f), juce::Justification::centredLeft);
}

juce::Label* ReverbLookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* label = LookAndFeel_V4::createSliderTextBox (slider);
    label->setFont (Theme::font (13.0f, true));
    label->setColour (juce::Label::textColourId, Theme::text);
    label->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    label->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    return label;
}
