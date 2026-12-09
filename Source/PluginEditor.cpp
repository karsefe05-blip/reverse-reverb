#include "PluginEditor.h"

using Theme::tr;

namespace
{
    juce::String formatSeconds (double s)
    {
        const int m = (int) (s / 60.0);
        return juce::String (m) + ":" + juce::String (s - m * 60.0, 1).paddedLeft ('0', 4);
    }

    void setStyle (juce::Button& b, const char* style)
    {
        if (b.getProperties()[Theme::styleId].toString() != style)
        {
            b.getProperties().set (Theme::styleId, style);
            b.repaint();
        }
    }
}

//==============================================================================
void DragFileButton::mouseDrag (const juce::MouseEvent& e)
{
    TextButton::mouseDrag (e);

    if (dragStarted || e.getDistanceFromDragStart() < 8 || makeFile == nullptr || ! isEnabled())
        return;

    dragStarted = true;
    const auto file = makeFile();

    if (file.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ file.getFullPathName() }, false, this);
}

void DragFileButton::mouseUp (const juce::MouseEvent& e)
{
    TextButton::mouseUp (e); // onClick checks wasDragged() during this call
    dragStarted = false;
}

//==============================================================================
void StatusPill::set (const juce::String& newText, juce::Colour newColour)
{
    if (newText != text || newColour != colour)
    {
        text = newText;
        colour = newColour;
        repaint();
    }
}

void StatusPill::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);

    g.setColour (Theme::bg2);
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    g.setColour (Theme::border);
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 1.0f);

    const auto dot = juce::Rectangle<float> (8.0f, 8.0f).withCentre ({ r.getX() + 16.0f, r.getCentreY() });
    g.setColour (colour.withAlpha (0.3f));
    g.fillEllipse (dot.expanded (3.0f));
    g.setColour (colour);
    g.fillEllipse (dot);

    g.setColour (Theme::text);
    g.setFont (Theme::font (13.0f));
    g.drawText (text, r.withTrimmedLeft (30.0f).withTrimmedRight (12.0f), juce::Justification::centredLeft, true);
}

//==============================================================================
ReverseReverbEditor::ReverseReverbEditor (ReverseReverbProcessor& p)
    : AudioProcessorEditor (&p), reverbProcessor (p), waveform (p)
{
    setLookAndFeel (&lookAndFeel);

    addAndMakeVisible (waveform);
    addAndMakeVisible (status);

    hintLabel.setText (tr ("Cetvele tıkla: oradan dinle (Space: çal/dur)   ·   Sürükle: bölge seç   ·   Sağ tık / Del: sil   ·   Tekerlek: zoom   ·   Shift+Tekerlek: kaydır   ·   Çift tık: tümünü göster"),
                       juce::dontSendNotification);
    hintLabel.setColour (juce::Label::textColourId, Theme::dim);
    hintLabel.setFont (Theme::font (12.0f));
    addAndMakeVisible (hintLabel);

    for (auto* b : { &recButton, &previewButton, &okButton, &deleteButton, &clearButton, &applyAllButton,
                     static_cast<juce::TextButton*> (&dragSelectedButton), static_cast<juce::TextButton*> (&dragAllButton) })
        addAndMakeVisible (*b);

    recButton.onClick = [this]
    {
        reverbProcessor.setRecording (! reverbProcessor.isRecording());
        timerCallback();
    };

    previewButton.onClick = [this]
    {
        if (reverbProcessor.isPreviewing())
        {
            reverbProcessor.stopPreview();
            return;
        }

        // Start a little before the selected swell, or where the last preview started.
        auto from = reverbProcessor.getLastPreviewStart();
        {
            const juce::ScopedLock sl (reverbProcessor.getRegionLock());
            const auto& regions = reverbProcessor.getRegions();
            const auto idx = (size_t) reverbProcessor.getSelectedRegion();
            if (idx < regions.size())
            {
                const auto& r = regions[idx];
                from = (r.swell.getNumSamples() > 0 ? r.swellStart : r.start)
                     - (juce::int64) (0.5 * r.sampleRate);
            }
        }
        reverbProcessor.startPreview (from);
    };

    okButton.setButtonText (tr ("OK  ·  Ters Reverb Oluştur"));
    setStyle (okButton, "primary");
    okButton.onClick = [this] { reverbProcessor.renderAll(); };

    deleteButton.setButtonText (tr ("Seçiliyi Sil"));
    deleteButton.onClick = [this] { reverbProcessor.removeRegion (reverbProcessor.getSelectedRegion()); };

    clearButton.setButtonText (tr ("Hepsini Sil"));
    clearButton.onClick = [this] { reverbProcessor.clearRegions(); };

    applyAllButton.setButtonText (tr ("Tümüne uygula"));
    applyAllButton.setTooltip (tr ("Bu knob ayarlarını bütün bölgelere kopyalar"));
    applyAllButton.onClick = [this] { reverbProcessor.applyKnobsToAll(); };

    dragSelectedButton.setButtonText (tr ("⇲  Seçili Swell"));
    dragSelectedButton.makeFile = [this] { return reverbProcessor.exportRegion (reverbProcessor.getSelectedRegion()); };
    dragSelectedButton.onClick = [this] { if (! dragSelectedButton.wasDragged()) exportAndReveal (false); };

    dragAllButton.setButtonText (tr ("⇲  Hepsi  (şarkı başına bırak)"));
    dragAllButton.makeFile = [this] { return reverbProcessor.exportAllFromSongStart(); };
    dragAllButton.onClick = [this] { if (! dragAllButton.wasDragged()) exportAndReveal (true); };

    playToggle.setButtonText (tr ("Plugin swell'leri çalsın"));
    addAndMakeVisible (playToggle);
    playAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        reverbProcessor.apvts, "play", playToggle);

    const std::array<std::pair<const char*, const char*>, 3> specs {{
        { "length", "LENGTH" },
        { "tone",   "TONE" },
        { "level",  "LEVEL" },
    }};

    for (size_t i = 0; i < knobs.size(); ++i)
    {
        auto& k = knobs[i];

        k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 90, 22);
        k.slider.setRotaryParameters (juce::degreesToRadians (225.0f), juce::degreesToRadians (495.0f), true);
        k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        k.slider.setColour (juce::Slider::textBoxTextColourId, Theme::text);
        addAndMakeVisible (k.slider);

        k.label.setText (specs[i].second, juce::dontSendNotification);
        k.label.setJustificationType (juce::Justification::centred);
        k.label.setColour (juce::Label::textColourId, Theme::dim);
        k.label.setFont (Theme::font (11.5f, true).withKerningFactor (0.12f));
        addAndMakeVisible (k.label);

        k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
            reverbProcessor.apvts, specs[i].first, k.slider);
    }

    setSize (980, 560);
    startTimerHz (30);
    timerCallback();
}

ReverseReverbEditor::~ReverseReverbEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void ReverseReverbEditor::exportAndReveal (bool all)
{
    const auto file = all ? reverbProcessor.exportAllFromSongStart()
                          : reverbProcessor.exportRegion (reverbProcessor.getSelectedRegion());
    if (file.existsAsFile())
        file.revealToUser();
}

//==============================================================================
void ReverseReverbEditor::timerCallback()
{
    // Knob moves go into the selected region (if any).
    reverbProcessor.applyKnobsToSelected();

    const bool rec = reverbProcessor.isRecording();
    const bool previewing = reverbProcessor.isPreviewing();
    const double sr = reverbProcessor.getWorkingSampleRate();
    const double recorded = (double) reverbProcessor.getCaptureLength() / sr;

    int numRegions = 0, numRendered = 0;
    bool selectedRendered = false;
    {
        const juce::ScopedLock sl (reverbProcessor.getRegionLock());
        const auto& regions = reverbProcessor.getRegions();
        for (const auto& r : regions)
        {
            ++numRegions;
            numRendered += r.swell.getNumSamples() > 0 ? 1 : 0;
        }

        const auto idx = (size_t) reverbProcessor.getSelectedRegion();
        selectedRendered = idx < regions.size() && regions[idx].swell.getNumSamples() > 0;
    }
    const bool hasSelection = reverbProcessor.getSelectedRegion() >= 0;
    const bool needsRender = reverbProcessor.needsRender();

    // Transport buttons.
    recButton.setButtonText (rec ? tr ("■  Kaydı Durdur") : tr ("●  Kayıt"));
    setStyle (recButton, rec ? "danger" : "");

    previewButton.setButtonText (previewing ? tr ("■  Dur") : tr ("▶  Çal"));
    setStyle (previewButton, previewing ? "success" : "");
    previewButton.setEnabled (! rec && ! reverbProcessor.isHostPlaying());

    // Status pill.
    if (rec)
        status.set (reverbProcessor.isHostPlaying()
                        ? tr ("Kaydediliyor  ") + formatSeconds (recorded)
                        : tr ("Kayda hazır: FL Studio'da Play'e bas (Song modu)"),
                    Theme::rec);
    else if (needsRender)
        status.set (tr ("Değişiklik var: OK'e bas"), Theme::amber);
    else if (previewing)
        status.set (tr ("Önizleme çalıyor"), Theme::green);
    else if (reverbProcessor.getCaptureStart() >= 0 || numRegions > 0)
        status.set ((reverbProcessor.getCaptureStart() >= 0 ? tr ("Kayıt ") + formatSeconds (recorded) + "   ·   " : juce::String())
                        + juce::String (numRegions) + tr (" bölge  ·  ") + juce::String (numRendered) + tr (" swell hazır"),
                    numRendered > 0 ? Theme::cyan : Theme::dim);
    else
        status.set (tr ("Hazır"), Theme::dim);

    // OK glows when something needs rendering.
    okButton.setEnabled (numRegions > 0 && ! rec);
    if ((bool) okButton.getProperties()[Theme::glowId] != needsRender)
    {
        okButton.getProperties().set (Theme::glowId, needsRender);
        okButton.repaint();
    }

    deleteButton.setEnabled (hasSelection);
    clearButton.setEnabled (numRegions > 0);
    applyAllButton.setEnabled (numRegions > 1 || (numRegions == 1 && ! hasSelection));

    // Card title says what the knobs are editing.
    const auto title = hasSelection
        ? tr ("SWELL  ·  BÖLGE ") + juce::String (reverbProcessor.getSelectedRegion() + 1)
        : tr ("SWELL  ·  YENİ BÖLGELER İÇİN");
    if (title != swellCardTitle)
    {
        swellCardTitle = title;
        repaint (swellCard);
    }
    dragSelectedButton.setEnabled (selectedRendered);
    dragAllButton.setEnabled (numRendered > 0);

    waveform.update();
}

//==============================================================================
void ReverseReverbEditor::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    // Background: deep gradient with a faint coloured haze at the top.
    g.setGradientFill (juce::ColourGradient (Theme::bg0.brighter (0.06f), 0.0f, 0.0f,
                                             Theme::bg0, 0.0f, bounds.getBottom(), false));
    g.fillAll();

    juce::ColourGradient haze (Theme::violet.withAlpha (0.10f), bounds.getWidth() * 0.15f, -40.0f,
                               Theme::violet.withAlpha (0.0f), bounds.getWidth() * 0.15f, 220.0f, true);
    g.setGradientFill (haze);
    g.fillRect (bounds.withHeight (220.0f));

    // Logo: a small reversed swell shape.
    const auto logo = juce::Rectangle<float> (20.0f, 18.0f, 34.0f, 34.0f);
    g.setGradientFill (juce::ColourGradient (Theme::violet, logo.getX(), logo.getBottom(),
                                             Theme::cyan, logo.getRight(), logo.getY(), false));
    g.fillRoundedRectangle (logo, 9.0f);

    // Bars rising into a "vocal" line: the swell.
    const float base = logo.getCentreY();
    for (int i = 0; i < 5; ++i)
    {
        const float t = (float) (i + 1) / 5.0f;
        const float h = 3.0f + std::pow (t, 1.6f) * 18.0f;
        g.setColour (juce::Colours::white.withAlpha (0.45f + 0.5f * t));
        g.fillRoundedRectangle (logo.getX() + 6.0f + (float) i * 4.2f, base - h * 0.5f, 2.6f, h, 1.3f);
    }
    g.setColour (juce::Colours::white);
    g.fillRoundedRectangle (logo.getRight() - 7.0f, logo.getY() + 6.0f, 2.4f, logo.getHeight() - 12.0f, 1.2f);

    // Title.
    g.setColour (Theme::text);
    g.setFont (Theme::font (20.0f, true).withKerningFactor (0.06f));
    g.drawText ("REVERSE", 66, 15, 110, 24, juce::Justification::centredLeft);

    g.setGradientFill (juce::ColourGradient (Theme::violet.brighter (0.3f), 146.0f, 0.0f, Theme::cyan, 236.0f, 0.0f, false));
    g.drawText ("REVERB", 146, 15, 110, 24, juce::Justification::centredLeft);

    g.setColour (Theme::dim);
    g.setFont (Theme::font (11.5f));
    g.drawText (tr ("vokal öncesi ters reverb tasarlayıcı"), 66, 37, 240, 16, juce::Justification::centredLeft);

    // Cards.
    Theme::drawCard (g, swellCard, swellCardTitle);
    Theme::drawCard (g, actionCard, tr ("İŞLEMLER  ·  FL'E AKTAR"));
}

void ReverseReverbEditor::resized()
{
    auto area = getLocalBounds().reduced (18, 0);

    // Header: logo/title (painted) | REC | PLAY | status pill
    auto header = area.removeFromTop (70).withTrimmedTop (16).withTrimmedBottom (16);
    header.removeFromLeft (300);
    recButton.setBounds (header.removeFromLeft (150));
    header.removeFromLeft (8);
    previewButton.setBounds (header.removeFromLeft (100));
    header.removeFromLeft (16);
    status.setBounds (header);

    // Bottom cards.
    area.removeFromBottom (18);
    auto bottom = area.removeFromBottom (190);
    swellCard = bottom.removeFromLeft (400);
    bottom.removeFromLeft (14);
    actionCard = bottom;

    {
        applyAllButton.setBounds (swellCard.getRight() - 14 - 104, swellCard.getY() + 8, 104, 22);

        auto inner = swellCard.reduced (14, 10);
        inner.removeFromTop (20);
        const int kw = inner.getWidth() / (int) knobs.size();
        for (auto& k : knobs)
        {
            auto col = inner.removeFromLeft (kw).reduced (6, 0);
            k.label.setBounds (col.removeFromTop (18));
            k.slider.setBounds (col);
        }
    }

    {
        auto inner = actionCard.reduced (16, 12);
        inner.removeFromTop (22);

        auto row1 = inner.removeFromTop (42);
        okButton.setBounds (row1.removeFromLeft (250));
        row1.removeFromLeft (10);
        deleteButton.setBounds (row1.removeFromLeft ((row1.getWidth() - 10) / 2));
        row1.removeFromLeft (10);
        clearButton.setBounds (row1);

        inner.removeFromTop (12);
        auto row2 = inner.removeFromTop (38);
        dragSelectedButton.setBounds (row2.removeFromLeft (170));
        row2.removeFromLeft (10);
        dragAllButton.setBounds (row2);

        inner.removeFromTop (12);
        playToggle.setBounds (inner.removeFromTop (26));
    }

    // Middle: waveform + hint.
    area.removeFromBottom (10);
    hintLabel.setBounds (area.removeFromBottom (20));
    area.removeFromBottom (4);
    waveform.setBounds (area);
}
