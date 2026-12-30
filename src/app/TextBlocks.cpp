#include "TextBlocks.h"
#include "Glossary.h"

using namespace juce;

Font RichText::fontFor (Style s, bool lead)
{
    if (s == Style::heading) return Font (FontOptions (17.0f, Font::bold));
    if (s == Style::small)   return Font (FontOptions (13.5f, lead ? Font::bold : Font::plain));
    return Font (FontOptions (15.0f, lead ? Font::bold : Font::plain));
}

void RichText::setLines (std::vector<Line> l)
{
    lines = std::move (l);
    laidOutFor = -1;
    layOut (getWidth());
    repaint();
}

String RichText::getPlainText() const
{
    StringArray a;
    for (auto& l : lines) a.add ((l.lead + " " + l.text).trim());
    return a.joinIntoString ("\n");
}

int RichText::heightFor (int width)
{
    layOut (width);
    return height;
}

void RichText::layOut (int width)
{
    if (width == laidOutFor || width <= 0) return;
    laidOutFor = width;
    runs.clear();
    spans.clear();
    float y = 0;
    for (int n = 0; n < (int) lines.size(); ++n)
    {
        const auto& line = lines[(size_t) n];
        const auto style = line.style;
        const auto indent = style == Style::bullet ? 14.0f : style == Style::warning ? 10.0f : line.swatch.isTransparent() ? 0.0f : 16.0f;
        const auto rowHeight = std::ceil (fontFor (style, false).getHeight() * 1.22f);
        if (style == Style::heading && n > 0) y += 8.0f;
        const auto top = y;
        auto x = indent;

        const auto place = [&] (const String& text, bool lead, const std::vector<Glossary::Match>& terms)
        {
            const auto font = fontFor (style, lead);
            const auto space = GlyphArrangement::getStringWidth (font, "a a") - GlyphArrangement::getStringWidth (font, "aa");
            std::set<int> seen;
            for (int start = 0; start < text.length();)
            {
                if (text[start] == ' ') { x += space; ++start; continue; }
                auto end = text.indexOfChar (start, ' ');
                if (end < 0) end = text.length();

                // One word, cut where a term begins or ends
                std::vector<Run> word;
                float w = 0;
                for (int at = start; at < end;)
                {
                    auto stop = end;
                    int term = -1, match = -1;
                    for (int m = 0; m < (int) terms.size(); ++m)
                    {
                        const auto& t = terms[(size_t) m];
                        if (at >= t.start && at < t.start + t.length) { term = t.term; match = m; stop = jmin (stop, t.start + t.length); }
                        else if (t.start > at)                        stop = jmin (stop, t.start);
                    }
                    Run r;
                    r.text = text.substring (at, stop);
                    r.w = GlyphArrangement::getStringWidth (font, r.text);
                    r.term = term;
                    r.lead = lead;
                    r.line = n;
                    if (match >= 0)
                    {
                        // Mark a term where it first appears in the line; its meaning shows everywhere
                        const auto isFirst = std::none_of (terms.begin(), terms.begin() + match, [&] (auto& t) { return t.term == term; });
                        r.underline = isFirst;
                    }
                    word.push_back (r);
                    w += r.w;
                    at = stop;
                }
                if (x + w > (float) width && x > indent + 1.0f)
                {
                    x = indent;
                    y += rowHeight;
                }
                for (auto& r : word)
                {
                    r.x = x;
                    r.y = y;
                    x += r.w;
                    runs.push_back (r);
                }
                start = end;
            }
        };
        if (line.lead.isNotEmpty())
        {
            place (line.lead, true, {});
            x += 8.0f;
        }
        place (line.text, style == Style::heading, style == Style::heading ? std::vector<Glossary::Match>() : Glossary::find (line.text));
        y += rowHeight + (style == Style::bullet ? 2.0f : style == Style::small ? 1.0f : 5.0f);
        spans.push_back ({ roundToInt (top), roundToInt (y) });
    }
    height = (int) std::ceil (y);
}

void RichText::paint (Graphics& g)
{
    for (size_t n = 0; n < lines.size() && n < spans.size(); ++n)
    {
        const auto [top, bottom] = spans[n];
        if (lines[n].style == Style::warning) { g.setColour (Theme::warning); g.fillRect (0, top + 2, 3, bottom - top - 7); }
        if (lines[n].style == Style::bullet)  { g.setColour (Theme::softInk); g.fillEllipse (4.0f, (float) top + 8.0f, 4.0f, 4.0f); }
        if (! lines[n].swatch.isTransparent()) { g.setColour (lines[n].swatch); g.fillRoundedRectangle (0.0f, (float) top + 7.0f, 11.0f, 3.0f, 1.5f); }
    }
    for (auto& r : runs)
    {
        if (! g.getClipBounds().toFloat().intersects (Rectangle<float> (r.x, r.y, r.w + 1.0f, 24.0f))) continue;
        const auto style = lines[(size_t) r.line].style;
        const auto font = fontFor (style, r.lead);
        const auto baseline = r.y + font.getAscent() + 1.0f;
        g.setColour (style == Style::small && ! r.lead ? Theme::softInk : Theme::ink);
        g.setFont (font);
        g.drawSingleLineText (r.text, roundToInt (r.x), roundToInt (baseline));
        if (r.underline)
        {
            g.setColour (Theme::softInk);
            for (float x = r.x; x < r.x + r.w - 1.0f; x += 3.0f) g.fillRect (x, baseline + 3.0f, 1.3f, 1.3f);
        }
    }
}

String RichText::getMeaningAt (Point<float> p) const
{
    for (auto& r : runs)
        if (r.term >= 0 && Rectangle<float> (r.x - 2.0f, r.y, r.w + 4.0f, 20.0f).contains (p))
            return Glossary::meaning (r.term);
    return {};
}

//==============================================================================
GraphView::GraphView (Graph g) : graph (std::move (g))
{
    addAndMakeVisible (title);
    title.addMouseListener (this, false);
    showValues();

    low = 1.0e9;
    high = -1.0e9;
    for (auto& l : graph.lines)
        for (auto y : l.y)
            if (std::isfinite (y)) { low = jmin (low, y); high = jmax (high, y); }
    if (low > high) { low = 0; high = 1; }
    if (high - low < 1.0) { const auto middle = (low + high) * 0.5; low = middle - 0.5; high = middle + 0.5; } // don't blow up tiny changes
    const auto rough = (high - low) / 3.0, power = std::pow (10.0, std::floor (std::log10 (rough)));
    step = power * (rough / power < 1.5 ? 1.0 : rough / power < 3.5 ? 2.0 : rough / power < 7.5 ? 5.0 : 10.0);
    low = std::floor (low / step + 0.001) * step;
    high = std::ceil (high / step - 0.001) * step;
}

void GraphView::setCurrentPosition (double percent)
{
    if (graph.overFrequency || approximatelyEqual (now, percent)) return;
    now = percent;
    repaint();
}

String GraphView::nameOfX (size_t i) const
{
    const auto x = graph.lines.front().x[i];
    if (graph.overFrequency) return x >= 1000.0 ? String (x / 1000.0, 1) + " kHz" : String (roundToInt (x)) + " Hz";
    return i < (size_t) graph.positions.size() ? graph.positions[(int) i] : String (roundToInt (x)) + "%";
}

// The title and colour keys; while the mouse is over the graph, also the values there
void GraphView::showValues()
{
    std::vector<RichText::Line> lines;
    const auto valid = hovered >= 0 && hovered < (int) graph.lines.front().x.size();
    const auto value = [&] (const Graph::Line& l)
    {
        const auto y = l.y[(size_t) hovered];
        return std::isfinite (y) ? String (y, std::abs (y) < 10.0 ? 1 : 0) + " " + graph.unit : String ("not measured");
    };
    const auto single = graph.lines.size() == 1;
    lines.push_back ({ graph.title + (valid ? ": at " + nameOfX ((size_t) hovered) + (single ? " " + value (graph.lines[0]) : String()) : graph.unit.isNotEmpty() ? ", in " + graph.unit : String()), RichText::Style::small });
    if (! single)
        for (size_t i = 0; i < graph.lines.size(); ++i)
            lines.push_back ({ graph.lines[i].name + (valid ? ": " + value (graph.lines[i]) : String()), RichText::Style::small, {}, Theme::series[i % 3] });
    title.setLines (lines);
}

void GraphView::resized()
{
    auto area = getLocalBounds().reduced (8, 6);
    title.setBounds (area.removeFromTop (title.heightFor (area.getWidth())));
    plot = area.toFloat().withTrimmedLeft (38.0f).withTrimmedRight (10.0f).withTrimmedTop (6.0f).withTrimmedBottom (18.0f);
}

float GraphView::xFor (double x) const
{
    if (graph.overFrequency) return plot.getX() + plot.getWidth() * (float) (std::log (x / 40.0) / std::log (400.0));
    return plot.getX() + plot.getWidth() * (float) (x / 100.0);
}

float GraphView::yFor (double y) const { return plot.getBottom() - plot.getHeight() * (float) ((y - low) / (high - low)); }

void GraphView::paint (Graphics& g)
{
    g.setColour (Theme::surface);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setFont (FontOptions (12.0f));

    for (double y = low; y <= high + step * 0.01; y += step)
    {
        g.setColour (std::abs (y - low) < step * 0.01 ? Theme::axis : Theme::grid);
        g.drawHorizontalLine (roundToInt (yFor (y)), plot.getX(), plot.getRight());
        g.setColour (Theme::softInk);
        g.drawText (String (std::abs (y) < step * 0.01 ? 0.0 : y, step < 1.0 ? 1 : 0), Rectangle<float> (0.0f, yFor (y) - 7.0f, plot.getX() - 5.0f, 14.0f), Justification::centredRight);
    }
    const auto label = [&] (double x, const String& text)
    {
        const auto w = GlyphArrangement::getStringWidth (Font (FontOptions (12.0f)), text) + 4.0f;
        g.drawText (text, Rectangle<float> (jlimit (0.0f, (float) getWidth() - w, xFor (x) - w * 0.5f), plot.getBottom() + 3.0f, w, 14.0f), Justification::centred);
    };
    const auto& xs = graph.lines.front().x;
    if (graph.overFrequency)
        for (auto [f, text] : { std::pair { 40.0, "40 Hz" }, std::pair { 100.0, "100" }, std::pair { 1000.0, "1 kHz" }, std::pair { 10000.0, "10 kHz" } }) label (f, text);
    else if (graph.positions.size() > 0)
        for (size_t i = 0; i < xs.size(); ++i) { if (xs.size() <= 5 || i == 0 || i + 1 == xs.size()) label (xs[i], graph.positions[(int) i]); }
    else
        for (double x : { 0.0, 50.0, 100.0 }) label (x, String (roundToInt (x)) + "%");

    if (now >= 0)
    {
        g.setColour (Theme::softInk);
        const float dashes[] { 6.0f, 4.0f };
        g.drawDashedLine ({ xFor (now), plot.getY(), xFor (now), plot.getBottom() }, dashes, 2, 1.5f);
    }
    if (hovered >= 0 && hovered < (int) xs.size())
    {
        g.setColour (Theme::axis);
        g.drawVerticalLine (roundToInt (xFor (xs[(size_t) hovered])), plot.getY(), plot.getBottom());
    }

    const auto dot = [&] (float x, float y, Colour c)
    {
        g.setColour (Theme::surface);
        g.fillEllipse (x - 6.0f, y - 6.0f, 12.0f, 12.0f);
        g.setColour (c);
        g.fillEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f);
    };
    for (size_t n = 0; n < graph.lines.size(); ++n)
    {
        const auto& l = graph.lines[n];
        const auto colour = Theme::series[n % 3];
        Path path;
        bool open = false;
        for (size_t i = 0; i < l.x.size(); ++i)
        {
            if (! std::isfinite (l.y[i])) { open = false; continue; }
            const Point<float> p { xFor (l.x[i]), yFor (l.y[i]) };
            if (graph.positions.size() > 0 && ! graph.overFrequency) dot (p.x, p.y, colour); // a switch has nothing in between
            else if (open)                                          path.lineTo (p);
            else                                                    path.startNewSubPath (p);
            open = true;
        }
        g.setColour (colour);
        g.strokePath (path, PathStrokeType (2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        if (hovered >= 0 && hovered < (int) l.x.size() && std::isfinite (l.y[(size_t) hovered])) dot (xFor (l.x[(size_t) hovered]), yFor (l.y[(size_t) hovered]), colour);
    }
}

void GraphView::mouseMove (const MouseEvent& e)
{
    const auto p = e.getEventRelativeTo (this).position;
    int best = -1;
    if (p.y >= plot.getY() - 6.0f)
    {
        const auto& xs = graph.lines.front().x;
        for (size_t i = 0; i < xs.size(); ++i)
            if (best < 0 || std::abs (xFor (xs[i]) - p.x) < std::abs (xFor (xs[(size_t) best]) - p.x)) best = (int) i;
    }
    if (std::exchange (hovered, best) != best) { showValues(); repaint(); }
}

void GraphView::mouseExit (const MouseEvent&)
{
    if (std::exchange (hovered, -1) != -1) { showValues(); repaint(); }
}
