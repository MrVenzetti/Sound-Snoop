#include "NowPanel.h"
#include "../WindowsApi.h"

using namespace juce;
using Style = RichText::Style;

NowPanel::NowPanel()
    : status (column.add (new RichText(), 6)), headline (column.add (new RichText(), 6)), message (column.add (new RichText(), 6)),
      glance (column.add (new RichText(), 2)), note (column.add (new RichText(), 8)),
      scales (addScales()), checks (column.add (new RichText(), 16)),
      turned (column.add (new RichText(), 14))
{
    turned.rules = Theme::line;
    graph = &column.add (new GraphView (Graph { "Frequency response", "dB", { { {}, { 40.0 }, { 0.0 } } }, true, {} }, 130, Range<double> (-12.0, 3.0)), 12);
    more = &column.add (new RichText());
    addAndMakeVisible (column);
    set ({});
}

std::array<ScaleView*, PanelNow::most> NowPanel::addScales()
{
    std::array<ScaleView*, PanelNow::most> all;
    for (auto& s : all) s = &column.add (new ScaleView());
    return all;
}

void NowPanel::setStatus (const StringArray& parts)
{
    std::vector<RichText::Line> l;
    for (auto& p : parts) l.push_back ({ p, Style::status, {}, {}, true });
    const auto height = status.getHeight();
    if (status.setLines (l) && status.heightFor (jmax (100, status.getWidth())) != height) column.stack();
}

void NowPanel::set (const State& s)
{
    const auto show = [] (RichText& t, Lines l) { const auto any = ! l.empty(); t.setVisible (any); return t.setLines (std::move (l)); };
    headline.setLines ({ { s.headline, Style::title } });
    show (message, s.message.isEmpty() ? Lines() : Lines { { s.message, Style::lead } });
    show (glance, s.glance.isEmpty() ? Lines() : Lines { { s.glance, Style::soft, "Whole plugin now" } });
    show (note, s.note.isEmpty() ? Lines() : Lines { { s.note, Style::small } });
    show (turned, s.turned);
    show (*more, s.more);
    const auto many = s.readings.size() > 4;
    for (size_t i = 0; i < scales.size(); ++i)
    {
        scales[i]->setVisible (i < s.readings.size());
        scales[i]->gapAfter = i + 1 == s.readings.size() ? 12 : many ? 2 : 6;
        if (i < s.readings.size()) { scales[i]->setReading (s.readings[i], many); scales[i]->resized(); }
    }
    show (checks, s.checks);
    graph->setVisible (s.graph.has_value());
    if (s.graph) graph->setGraph (*s.graph);
    column.stack();
}

//==============================================================================
static bool animationsOff()
{
    BOOL on = TRUE;
    SystemParametersInfoW (SPI_GETCLIENTAREAANIMATION, 0, &on, 0);
    return ! on;
}

Rings::Rings() : still (animationsOff()), vblank (this, [this] (double t) { frame (t); })
{
    setOpaque (true);
    setInterceptsMouseClicks (false, false);
}

void Rings::setLevel (float peak) { level = peak > 0.0f ? jlimit (0.0f, 1.0f, (Decibels::gainToDecibels (peak, -100.0f) + 60.0f) / 60.0f) : 0.0f; }

void Rings::frame (double t)
{
    if (still || t - last < 0.032) return;           // 30 pictures a second are plenty
    const auto step = (float) jmin (0.1, t - last);
    last = t;
    if (level > 0.15f && t - lastRing > 0.52 - 0.26 * level)
    {
        lastRing = t;
        rings.push_back ({ 180.0f, level });
    }
    if (rings.empty() && ! scanning) return;
    for (auto& r : rings) r.radius += 200.0f * step;
    rings.erase (std::remove_if (rings.begin(), rings.end(), [this] (auto& r) { return r.radius > (float) getWidth() * 0.75f; }), rings.end());
    angle = std::fmod (angle + step * 0.67, MathConstants<double>::twoPi);
    repaint();
}

static void drawRing (Graphics& g, Point<float> centre, float radius, Colour c, float thickness)
{
    g.setColour (c);
    g.drawEllipse (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (centre), thickness);
}

void Rings::drawBackground (Graphics& g) const
{
    const auto reach = (float) getWidth() * 0.62f;
    ColourGradient back (Theme::centre, centre, Theme::page, centre.translated (reach, 0.0f), true);
    back.addColour (0.42, Theme::deep);
    g.setGradientFill (back);
    g.fillAll();

    for (float r = 250.0f; r < reach; r += 46.0f) drawRing (g, centre, r, Theme::accent.withAlpha (0.15f * (1.0f - r / reach)), 1.0f);
}

void Rings::paint (Graphics& g)
{
    const auto scale = g.getInternalContext().getPhysicalPixelScaleFactor();
    if (background.isNull() || ! approximatelyEqual (scale, backgroundScale))
    {
        backgroundScale = scale;
        background = Image (Image::RGB, jmax (1, roundToInt ((float) getWidth() * scale)), jmax (1, roundToInt ((float) getHeight() * scale)), false);
        Graphics b (background);
        b.addTransform (AffineTransform::scale (scale));
        drawBackground (b);
    }
    g.drawImage (background, getLocalBounds().toFloat());

    const auto reach = (float) getWidth() * 0.62f;
    for (auto& r : rings)
    {
        const auto fade = jmax (0.0f, 1.0f - (r.radius - 180.0f) / ((float) getWidth() * 0.55f)) * r.strength;
        // A thin bright line in a soft glow. Drawn as a gradient, because large circles are slow to draw and gradients are not
        const auto outside = r.radius + 6.0f;
        const auto glow = Theme::accent.withAlpha (fade * 0.14f);
        ColourGradient c (glow.withAlpha (0.0f), centre, glow.withAlpha (0.0f), centre.translated (outside, 0.0f), true);
        c.addColour ((r.radius - 5.0f) / outside, glow.withAlpha (0.0f));
        c.addColour ((r.radius - 4.0f) / outside, glow);
        c.addColour ((r.radius - 1.2f) / outside, glow);
        c.addColour (r.radius / outside, Colour (0xffbefff4).withAlpha (fade * 0.85f));
        c.addColour ((r.radius + 1.2f) / outside, glow);
        c.addColour ((r.radius + 4.0f) / outside, glow);
        c.addColour ((r.radius + 5.0f) / outside, glow.withAlpha (0.0f));
        g.setGradientFill (c);
        g.fillRect (juce::Rectangle<float> (outside * 2.0f, outside * 2.0f).withCentre (centre));
    }
    if (scanning && ! still)
        for (int i = 1; i <= 24; ++i) // slices on top of each other, so the light builds up towards the front edge
        {
            Path beam;
            beam.addPieSegment (juce::Rectangle<float> (reach * 2.0f, reach * 2.0f).withCentre (centre), (float) angle - 0.6f * (float) i / 24.0f, (float) angle, 0.0f);
            g.setColour (Theme::accent.withAlpha (0.006f));
            g.fillPath (beam);
        }
}
