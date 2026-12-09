#include "WaveformView.h"
#include "Theme.h"

using Theme::tr;

WaveformView::WaveformView (ReverseReverbProcessor& p) : proc (p)
{
    setWantsKeyboardFocus (true);
}

//==============================================================================
double WaveformView::xToTime (float x) const
{
    return viewStart + (double) x / juce::jmax (1, getWidth()) * (viewEnd - viewStart);
}

float WaveformView::timeToX (double t) const
{
    return (float) ((t - viewStart) / (viewEnd - viewStart) * getWidth());
}

int WaveformView::regionAt (double t) const
{
    const juce::ScopedLock sl (proc.getRegionLock());
    const auto& regions = proc.getRegions();

    for (int i = (int) regions.size(); --i >= 0;)
    {
        const auto& r = regions[(size_t) i];
        const auto from = r.swell.getNumSamples() > 0 ? r.swellStart : r.start;
        if (t >= (double) from && t <= (double) r.end)
            return i;
    }
    return -1;
}

void WaveformView::fitToContent()
{
    const double sr = proc.getWorkingSampleRate();
    double from = 0.0, to = 0.0;
    bool any = false;

    if (proc.getCaptureStart() >= 0)
    {
        from = (double) proc.getCaptureStart();
        to = from + (double) juce::jmax<juce::int64> (proc.getCaptureLength(), (juce::int64) sr);
        any = true;
    }

    {
        const juce::ScopedLock sl (proc.getRegionLock());
        for (const auto& r : proc.getRegions())
        {
            from = any ? juce::jmin (from, (double) r.start) : (double) r.start;
            to   = any ? juce::jmax (to,   (double) r.end)   : (double) r.end;
            any = true;
        }
    }

    if (! any)
    {
        viewStart = 0.0;
        viewEnd = 10.0 * sr;
        return;
    }

    // Leave room on the left for the longest possible swell.
    viewStart = from - ReverseReverbProcessor::maxLengthSeconds * sr;
    viewEnd = to + 0.5 * sr;
}

void WaveformView::update()
{
    if (! userZoomed)
        fitToContent();
    repaint();
}

//==============================================================================
void WaveformView::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds();
    const auto r = area.toFloat();

    // Background with clipping to the rounded shape.
    juce::Path clip;
    clip.addRoundedRectangle (r, 12.0f);
    g.saveState();
    g.reduceClipRegion (clip);

    g.setGradientFill (juce::ColourGradient (Theme::bg2, 0.0f, r.getY(), Theme::bg1, 0.0f, r.getBottom(), false));
    g.fillRect (r);

    // Ruler band.
    g.setColour (Theme::bg3.withAlpha (0.55f));
    g.fillRect (area.withHeight (rulerHeight));
    g.setColour (Theme::border);
    g.drawHorizontalLine (rulerHeight, 0.0f, r.getWidth());

    drawTimeGrid (g, area);
    drawRegions (g, area);
    drawCapture (g, area);

    // Selection being dragged.
    if (selecting)
    {
        const float x1 = timeToX (juce::jmin (selA, selB)), x2 = timeToX (juce::jmax (selA, selB));
        g.setColour (Theme::amber.withAlpha (0.18f));
        g.fillRect (x1, (float) rulerHeight, x2 - x1, r.getHeight());
        g.setColour (Theme::amber.withAlpha (0.8f));
        g.drawVerticalLine ((int) x1, (float) rulerHeight, r.getBottom());
        g.drawVerticalLine ((int) x2, (float) rulerHeight, r.getBottom());
    }

    // Playhead: green while previewing inside the plugin, white for the host.
    const bool preview = proc.isPreviewing();
    const float px = timeToX ((double) (preview ? proc.getPreviewPosition() : proc.getHostPosition()));
    if (px >= 0.0f && px <= r.getWidth())
    {
        const auto colour = preview ? Theme::green
                                    : (proc.isHostPlaying() ? Theme::text : Theme::text.withAlpha (0.3f));
        g.setColour (colour.withAlpha (0.25f));
        g.fillRect (px - 1.5f, (float) rulerHeight, 3.0f, r.getHeight());
        g.setColour (colour);
        g.drawVerticalLine ((int) px, 0.0f, r.getBottom());

        juce::Path marker;
        marker.addTriangle (px - 6.0f, 2.0f, px + 6.0f, 2.0f, px, 11.0f);
        g.fillPath (marker);
    }

    // Empty state.
    if (proc.getCaptureStart() < 0 && proc.getRegions().empty())
    {
        auto text = area.withTrimmedTop (rulerHeight).reduced (20);
        g.setColour (Theme::text.withAlpha (0.85f));
        g.setFont (Theme::font (17.0f, true));
        g.drawText (tr ("Henüz kayıt yok"), text.withTrimmedBottom (text.getHeight() / 2).withTrimmedTop (text.getHeight() / 2 - 26),
                    juce::Justification::centredBottom);

        g.setColour (Theme::dim);
        g.setFont (Theme::font (13.5f));
        g.drawText (tr ("KAYIT'a bas  →  FL Studio'da vokali çal  →  dur, sonra vokalin başını fareyle seç"),
                    text.withTrimmedTop (text.getHeight() / 2 + 6).withHeight (22), juce::Justification::centredTop);
    }

    g.restoreState();

    g.setColour (Theme::border);
    g.drawRoundedRectangle (r.reduced (0.5f), 12.0f, 1.0f);
}

void WaveformView::drawTimeGrid (juce::Graphics& g, juce::Rectangle<int> area) const
{
    const double sr = proc.getWorkingSampleRate();
    const double visibleSeconds = (viewEnd - viewStart) / sr;
    const double targetStep = visibleSeconds / juce::jmax (1.0, area.getWidth() / 90.0);

    double step = 60.0;
    for (double s : { 0.05, 0.1, 0.25, 0.5, 1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0 })
        if (s >= targetStep) { step = s; break; }

    g.setFont (Theme::font (11.0f));

    for (double t = std::ceil (viewStart / sr / step) * step; t * sr < viewEnd; t += step)
    {
        const float x = timeToX (t * sr);

        g.setColour (Theme::border.withAlpha (0.45f));
        g.drawVerticalLine ((int) x, (float) rulerHeight, (float) area.getBottom());

        g.setColour (Theme::dim);
        g.drawVerticalLine ((int) x, (float) rulerHeight - 6.0f, (float) rulerHeight);

        const double at = std::abs (t) < 1.0e-9 ? 0.0 : std::abs (t);
        const int mins = (int) std::floor (at / 60.0);
        const double secs = at - mins * 60.0;
        const auto label = (t < -1.0e-9 ? juce::String ("-") : juce::String())
                         + juce::String (mins) + ":"
                         + juce::String (secs, step < 1.0 ? 2 : 0).paddedLeft ('0', step < 1.0 ? 5 : 2);

        g.drawText (label, (int) x + 4, 2, 70, rulerHeight - 4, juce::Justification::centredLeft);
    }

    // Centre line.
    const float mid = (float) (area.getCentreY() + rulerHeight / 2);
    g.setColour (Theme::border.withAlpha (0.6f));
    g.drawHorizontalLine ((int) mid, 0.0f, (float) area.getWidth());
}

namespace
{
    // Builds a filled, mirrored waveform shape from per-pixel peaks.
    juce::Path makeWaveShape (const std::vector<std::pair<int, float>>& peaks, float mid, float halfH)
    {
        juce::Path p;
        if (peaks.empty())
            return p;

        p.startNewSubPath ((float) peaks.front().first, mid);
        for (const auto& [x, peak] : peaks)
            p.lineTo ((float) x, mid - juce::jmin (1.0f, peak) * halfH);
        for (auto it = peaks.rbegin(); it != peaks.rend(); ++it)
            p.lineTo ((float) it->first, mid + juce::jmin (1.0f, it->second) * halfH);
        p.closeSubPath();
        return p;
    }
}

void WaveformView::drawCapture (juce::Graphics& g, juce::Rectangle<int> area) const
{
    const auto cs = proc.getCaptureStart();
    const auto clen = proc.getCaptureLength();
    if (cs < 0 || clen <= 0)
        return;

    const float top = (float) rulerHeight;
    const float mid = (top + (float) area.getBottom()) * 0.5f;
    const float halfH = ((float) area.getBottom() - top) * 0.40f;
    const double samplesPerPixel = (viewEnd - viewStart) / juce::jmax (1, area.getWidth());
    const bool useRaw = samplesPerPixel < ReverseReverbProcessor::peakBinSize && ! proc.isRecording();
    const auto& raw = proc.getCaptureBuffer();

    std::vector<std::pair<int, float>> peaks;
    peaks.reserve ((size_t) area.getWidth());

    for (int x = 0; x < area.getWidth(); ++x)
    {
        auto i0 = (juce::int64) std::floor (xToTime ((float) x)) - cs;
        auto i1 = (juce::int64) std::floor (xToTime ((float) x + 1.0f)) - cs;
        if (i1 <= 0)
            continue;
        if (i0 >= clen)
            break;

        i0 = juce::jlimit<juce::int64> (0, clen, i0);
        i1 = juce::jlimit<juce::int64> (0, clen, juce::jmax (i1, i0 + 1));

        float peak = 0.0f;

        if (useRaw)
        {
            for (auto i = i0; i < i1; ++i)
                peak = juce::jmax (peak, std::abs (raw.getSample (0, (int) i)), std::abs (raw.getSample (1, (int) i)));
        }
        else
        {
            const int b0 = (int) (i0 / ReverseReverbProcessor::peakBinSize);
            const int b1 = (int) ((i1 - 1) / ReverseReverbProcessor::peakBinSize);
            for (int b = b0; b <= b1; ++b)
                peak = juce::jmax (peak, proc.getCapturePeak (b));
        }

        peaks.emplace_back (x, juce::jmax (0.004f, peak));
    }

    juce::ColourGradient grad (Theme::text.withAlpha (0.35f), 0.0f, mid - halfH,
                               Theme::text.withAlpha (0.35f), 0.0f, mid + halfH, false);
    grad.addColour (0.5, Theme::text.withAlpha (0.92f));
    g.setGradientFill (grad);
    g.fillPath (makeWaveShape (peaks, mid, halfH));
}

void WaveformView::drawRegions (juce::Graphics& g, juce::Rectangle<int> area) const
{
    const juce::ScopedLock sl (proc.getRegionLock());
    const auto& regions = proc.getRegions();

    const float top = (float) rulerHeight;
    const float bottom = (float) area.getBottom();
    const float mid = (top + bottom) * 0.5f;
    const float halfH = (bottom - top) * 0.40f;

    for (int ri = 0; ri < (int) regions.size(); ++ri)
    {
        const auto& r = regions[(size_t) ri];
        const bool selected = ri == proc.getSelectedRegion();

        // The swell, drawn where it will play: right before the vocal.
        if (r.swell.getNumSamples() > 0)
        {
            const float sx1 = timeToX ((double) r.swellStart);
            const float sx2 = timeToX ((double) r.start);

            // Glow that grows towards the vocal.
            juce::ColourGradient glow (Theme::violet.withAlpha (0.0f), sx1, 0.0f,
                                       Theme::cyan.withAlpha (selected ? 0.22f : 0.12f), sx2, 0.0f, false);
            g.setGradientFill (glow);
            g.fillRect (sx1, top, sx2 - sx1, bottom - top);

            std::vector<std::pair<int, float>> peaks;
            const int xFrom = juce::jmax (0, (int) sx1), xTo = juce::jmin (area.getWidth(), (int) std::ceil (sx2));

            for (int x = xFrom; x < xTo; ++x)
            {
                auto i0 = (juce::int64) xToTime ((float) x) - r.swellStart;
                auto i1 = (juce::int64) xToTime ((float) x + 1.0f) - r.swellStart;
                i0 = juce::jlimit<juce::int64> (0, r.swell.getNumSamples(), i0);
                i1 = juce::jlimit<juce::int64> (0, r.swell.getNumSamples(), juce::jmax (i1, i0 + 1));

                float peak = 0.0f;
                for (auto i = i0; i < i1; ++i)
                    peak = juce::jmax (peak, std::abs (r.swell.getSample (0, (int) i)), std::abs (r.swell.getSample (1, (int) i)));

                peaks.emplace_back (x, peak);
            }

            g.setGradientFill (juce::ColourGradient (Theme::violet, sx1, 0.0f, Theme::cyan, sx2, 0.0f, false));
            g.fillPath (makeWaveShape (peaks, mid, halfH));
        }

        // The selected vocal part.
        const float x1 = timeToX ((double) r.start), x2 = timeToX ((double) r.end);

        g.setColour (Theme::amber.withAlpha (selected ? 0.16f : 0.07f));
        g.fillRect (x1, top, x2 - x1, bottom - top);

        g.setColour (Theme::amber.withAlpha (selected ? 0.9f : 0.35f));
        g.drawRect (juce::Rectangle<float> (x1, top, x2 - x1, bottom - top), 1.0f);

        // Strong line where the vocal starts (= where the swell ends).
        g.setColour (Theme::amber);
        g.fillRect (x1 - 1.0f, top, 2.0f, bottom - top);

        // Number chip.
        const auto chip = juce::Rectangle<float> (x1 + 5.0f, top + 6.0f, 20.0f, 16.0f);
        g.setColour (selected ? Theme::amber : Theme::amber.withAlpha (0.55f));
        g.fillRoundedRectangle (chip, 4.0f);
        g.setColour (Theme::bg0);
        g.setFont (Theme::font (11.0f, true));
        g.drawText (juce::String (ri + 1), chip, juce::Justification::centred);
    }
}

//==============================================================================
void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    grabKeyboardFocus();
    const double t = xToTime ((float) e.x);

    // Ruler: jump the preview playhead there and play.
    if (e.y < rulerHeight && ! e.mods.isPopupMenu())
    {
        scrubbing = true;
        proc.startPreview ((juce::int64) t);
        repaint();
        return;
    }

    const int hit = regionAt (t);

    if (e.mods.isPopupMenu())
    {
        if (hit >= 0)
            proc.removeRegion (hit);
        repaint();
        return;
    }

    if (hit >= 0 && ! e.mods.isAltDown())
    {
        proc.selectRegion (hit);
        repaint();
        return;
    }

    // Clicking empty space deselects: the knobs then set the defaults for new regions.
    if (hit < 0)
        proc.selectRegion (-1);

    // Start a new selection (Alt forces a new one even on top of an existing region).
    if (! proc.isRecording() && proc.getCaptureStart() >= 0)
    {
        selecting = true;
        selA = selB = t;
    }
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (scrubbing)
    {
        proc.startPreview ((juce::int64) xToTime ((float) e.x));
        repaint();
        return;
    }

    if (selecting)
    {
        selB = xToTime ((float) e.x);
        repaint();
    }
}

void WaveformView::mouseUp (const juce::MouseEvent&)
{
    scrubbing = false;

    if (! selecting)
        return;

    selecting = false;

    if (std::abs (timeToX (selB) - timeToX (selA)) > 4.0f)
        proc.addRegion ((juce::int64) juce::jmin (selA, selB), (juce::int64) juce::jmax (selA, selB));

    repaint();
}

void WaveformView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (e.y < rulerHeight)
        return;

    userZoomed = false;
    update();
}

void WaveformView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const double span = viewEnd - viewStart;
    const bool scroll = e.mods.isShiftDown() || std::abs (w.deltaX) > std::abs (w.deltaY);

    if (scroll)
    {
        const double delta = (std::abs (w.deltaX) > std::abs (w.deltaY) ? w.deltaX : w.deltaY);
        const double shift = -delta * span * 0.5;
        viewStart += shift;
        viewEnd += shift;
    }
    else
    {
        const double anchor = xToTime ((float) e.x);
        const double minSpan = 0.05 * proc.getWorkingSampleRate();
        double factor = std::exp (-w.deltaY * 2.0);
        if (span * factor < minSpan)
            factor = minSpan / span;

        viewStart = anchor - (anchor - viewStart) * factor;
        viewEnd   = anchor + (viewEnd - anchor) * factor;
    }

    userZoomed = true;
    repaint();
}

bool WaveformView::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::deleteKey || key == juce::KeyPress::backspaceKey)
    {
        proc.removeRegion (proc.getSelectedRegion());
        repaint();
        return true;
    }

    if (key == juce::KeyPress::spaceKey)
    {
        if (proc.isPreviewing())
            proc.stopPreview();
        else
            proc.startPreview (proc.getLastPreviewStart());
        repaint();
        return true;
    }
    return false;
}
