#include "TextBlocks.h"
#include "Glossary.h"

using namespace juce;

Font RichText::fontFor (Style s, bool lead)
{
    switch (s)
    {
        case Style::title:   return Type::font (32.0f, Type::light, -0.02f);
        case Style::heading: return Type::font (18.0f, Type::medium);
        case Style::lead:    return Type::font (18.5f);
        case Style::small:   return Type::font (14.5f, lead ? Type::semibold : Type::regular);
        case Style::status:
        case Style::key:     return Type::font (14.0f, lead ? Type::semibold : Type::regular);
        default:             return Type::font (15.5f, lead ? Type::semibold : Type::regular);
    }
}

bool RichText::setLines (std::vector<Line> l)
{
    const auto same = l.size() == lines.size() && std::equal (l.begin(), l.end(), lines.begin(), [] (auto& x, auto& y)
        { return x.text == y.text && x.lead == y.lead && x.style == y.style && x.swatch == y.swatch && x.sameRow == y.sameRow; });
    if (same) return false;
    lines = std::move (l);
    laidOutFor = -1;
    layOut (getWidth());
    repaint();
    return true;
}

String RichText::toPlainText (const std::vector<Line>& lines)
{
    StringArray a;
    for (auto& l : lines) a.add ((l.lead + " " + l.text).trim());
    return a.joinIntoString ("\n");
}

String RichText::getPlainText() const { return toPlainText (lines); }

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
    swatches.clear();
    const auto padding = rules.isTransparent() ? 0.0f : 12.0f;
    float y = padding, x = 0, rowTop = padding;
    for (int n = 0; n < (int) lines.size(); ++n)
    {
        const auto& line = lines[(size_t) n];
        const auto style = line.style;
        const auto indent = style == Style::bullet ? 14.0f : style == Style::warning ? 10.0f : 0.0f;
        const auto rowHeight = std::ceil (fontFor (style, false).getHeight() * (style == Style::title ? 0.98f : style == Style::key || style == Style::status ? 1.12f : 1.2f));
        if (style == Style::heading && n > 0) y += 8.0f;
        const auto swatchWidth = line.swatch.isTransparent() ? 0.0f : 26.0f;
        const auto whole = swatchWidth + Type::width (fontFor (style, false), line.text) + (line.lead.isEmpty() ? 0.0f : Type::width (fontFor (style, true), line.lead) + 8.0f);
        if (line.sameRow && n > 0 && x + 18.0f + whole <= (float) width)
        {
            y = rowTop;
            x += 18.0f;
        }
        else
            x = indent;
        const auto top = y;
        swatches.push_back ({ x, y + rowHeight * 0.5f });
        x += swatchWidth;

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
                if (x + w > (float) width && x > indent + swatchWidth + 1.0f)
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
        place (line.text, style == Style::heading, style == Style::heading || style == Style::title || style == Style::lead || style == Style::status ? std::vector<Glossary::Match>() : Glossary::find (line.text));
        rowTop = y;
        y += rowHeight + (style == Style::bullet ? 2.0f : style == Style::small ? 1.0f : style == Style::key || style == Style::status ? 0.0f : 5.0f);
        spans.push_back ({ roundToInt (top), roundToInt (y) });
    }
    height = (int) std::ceil (y + (rules.isTransparent() ? 0.0f : padding - 5.0f));
}

void RichText::paint (Graphics& g)
{
    if (! rules.isTransparent())
    {
        g.setColour (rules);
        g.fillRect (0, 0, getWidth(), 1);
        g.fillRect (0, getHeight() - 1, getWidth(), 1);
    }
    for (size_t n = 0; n < lines.size() && n < spans.size(); ++n)
    {
        const auto [top, bottom] = spans[n];
        if (lines[n].style == Style::warning)
        {
            g.setColour (Theme::warning.withAlpha (0.16f));
            g.fillRoundedRectangle (0.0f, (float) top - 3.0f, (float) getWidth(), (float) (bottom - top) + 1.0f, 5.0f);
            g.setColour (Theme::warning);
            g.fillRect (0, top - 3, 3, bottom - top + 1);
        }
        if (lines[n].style == Style::bullet)   { g.setColour (Theme::accent); g.fillRect (0.0f, (float) top + 11.0f, 8.0f, 1.5f); }
        if (! lines[n].swatch.isTransparent()) { g.setColour (lines[n].swatch); g.fillRoundedRectangle (swatches[n].x, swatches[n].y - 1.0f, 18.0f, 2.5f, 1.2f); }
    }
    for (auto& r : runs)
    {
        const auto style = lines[(size_t) r.line].style;
        if (! g.getClipBounds().toFloat().intersects (Rectangle<float> (r.x, r.y, r.w + 1.0f, style == Style::title ? 42.0f : 26.0f))) continue;
        const auto font = fontFor (style, r.lead);
        const auto baseline = r.y + font.getAscent() + 1.0f;
        g.setColour ((style == Style::small || style == Style::soft || style == Style::key || style == Style::status) && ! r.lead ? Theme::softInk : Theme::ink);
        g.setFont (font);
        g.drawSingleLineText (r.text, roundToInt (r.x), roundToInt (baseline));
        if (r.underline)
        {
            g.setColour (Theme::softInk);
            for (float x = r.x; x < r.x + r.w - 1.0f; x += 3.5f) g.fillRect (x, baseline + 3.5f, 1.3f, 1.3f);
        }
    }
}

String RichText::getMeaningAt (Point<float> p) const
{
    for (auto& r : runs)
        if (r.term >= 0 && Rectangle<float> (r.x - 2.0f, r.y, r.w + 4.0f, 23.0f).contains (p))
            return Glossary::meaning (r.term);
    return {};
}

//==============================================================================
GraphView::GraphView (Graph g, int h, std::optional<Range<double>> least) : graph (std::move (g)), plotHeight (h), atLeast (least)
{
    addAndMakeVisible (title);
    title.addMouseListener (this, false);
    showValues();
    findScale();
}

void GraphView::setGraph (Graph g)
{
    graph = std::move (g);
    hovered = -1;
    showValues();
    findScale();
    repaint();
}

void GraphView::findScale()
{
    low = 1.0e9;
    high = -1.0e9;
    for (auto& l : graph.lines)
        for (auto y : l.y)
            if (std::isfinite (y)) { low = jmin (low, y); high = jmax (high, y); }
    if (low > high) { low = 0; high = 1; }
    if (atLeast) { low = jmin (low, atLeast->getStart()); high = jmax (high, atLeast->getEnd()); }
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
    lines.push_back ({ valid ? "at " + nameOfX ((size_t) hovered) + (single ? ": " + value (graph.lines[0]) : String()) : String(), RichText::Style::key,
                       graph.title + (! valid && graph.unit.isNotEmpty() ? ", in " + graph.unit : String()) });
    if (! single)
        for (size_t i = 0; i < graph.lines.size(); ++i)
            lines.push_back ({ graph.lines[i].name + (valid ? ": " + value (graph.lines[i]) : String()), RichText::Style::key, {}, Theme::series[i % 3], true });
    title.setLines (lines);
}

void GraphView::resized()
{
    auto area = getLocalBounds();
    title.setBounds (area.removeFromTop (title.heightFor (area.getWidth())));
    plot = area.toFloat().withTrimmedLeft (36.0f).withTrimmedRight (12.0f).withTrimmedTop (10.0f).withTrimmedBottom (23.0f);
}

float GraphView::xFor (double x) const
{
    if (graph.overFrequency) return plot.getX() + plot.getWidth() * (float) (std::log (x / 40.0) / std::log (500.0));
    return plot.getX() + plot.getWidth() * (float) (x / 100.0);
}

float GraphView::yFor (double y) const { return plot.getBottom() - plot.getHeight() * (float) ((y - low) / (high - low)); }

void GraphView::paint (Graphics& g)
{
    const auto small = Type::font (12.5f);
    g.setFont (small);

    for (double y = low; y <= high + step * 0.01; y += step)
    {
        g.setColour (std::abs (y - low) < step * 0.01 ? Theme::softInk.withAlpha (0.7f) : Theme::line);
        g.drawHorizontalLine (roundToInt (yFor (y)), plot.getX(), plot.getRight());
        g.setColour (Theme::softInk);
        g.drawText (String (std::abs (y) < step * 0.01 ? 0.0 : y, step < 1.0 ? 1 : 0), Rectangle<float> (0.0f, yFor (y) - 7.0f, plot.getX() - 5.0f, 14.0f), Justification::centredRight);
    }
    const auto label = [&] (double x, const String& text)
    {
        const auto w = Type::width (small, text) + 4.0f;
        g.drawText (text, Rectangle<float> (jlimit (0.0f, (float) getWidth() - w, xFor (x) - w * 0.5f), plot.getBottom() + 7.0f, w, 15.0f), Justification::centred);
    };
    const auto& xs = graph.lines.front().x;
    if (graph.overFrequency)
        for (auto [f, text] : { std::pair { 40.0, "40 Hz" }, std::pair { 100.0, plot.getWidth() < 270.0f ? "" : "100" }, std::pair { 1000.0, "1 kHz" }, std::pair { 10000.0, "10 kHz" } }) label (f, text);
    else if (graph.positions.size() > 0)
        for (size_t i = 0; i < xs.size(); ++i) { if (xs.size() <= 5 || i == 0 || i + 1 == xs.size()) label (xs[i], graph.positions[(int) i]); }
    else
        for (double x : { 0.0, 50.0, 100.0 }) label (x, String (roundToInt (x)) + "%");

    if (now >= 0)
    {
        g.setColour (Theme::ink);
        const float dashes[] { 3.0f, 4.0f };
        g.drawDashedLine ({ xFor (now), plot.getY(), xFor (now), plot.getBottom() }, dashes, 2, 1.2f);
    }
    if (hovered >= 0 && hovered < (int) xs.size())
    {
        g.setColour (Theme::softInk);
        g.drawVerticalLine (roundToInt (xFor (xs[(size_t) hovered])), plot.getY(), plot.getBottom());
    }

    const auto dot = [&] (float x, float y, Colour c)
    {
        g.setColour (Theme::deep);
        g.fillEllipse (x - 6.0f, y - 6.0f, 12.0f, 12.0f);
        g.setColour (c);
        g.fillEllipse (x - 4.0f, y - 4.0f, 8.0f, 8.0f);
    };
    // A soft fill under the first line
    if (graph.overFrequency || graph.positions.isEmpty())
    {
        const auto& l = graph.lines.front();
        Path fill;
        float lastX = 0;
        bool open = false;
        const auto close = [&] { if (open) { fill.lineTo (lastX, plot.getBottom()); fill.closeSubPath(); } open = false; };
        for (size_t i = 0; i < l.x.size(); ++i)
        {
            if (! std::isfinite (l.y[i])) { close(); continue; }
            const auto x = xFor (l.x[i]);
            if (! open) fill.startNewSubPath (x, plot.getBottom());
            fill.lineTo (x, yFor (l.y[i]));
            lastX = x;
            open = true;
        }
        close();
        g.setGradientFill ({ Theme::series[0].withAlpha (0.22f), 0.0f, plot.getY(), Theme::series[0].withAlpha (0.0f), 0.0f, plot.getBottom(), false });
        g.fillPath (fill);
    }

    for (size_t n = graph.lines.size(); n-- > 0;)
    {
        const auto& l = graph.lines[n];
        const auto colour = Theme::series[n % 3];
        Path path;
        bool open = false;
        for (size_t i = 0; i < l.x.size(); ++i)
        {
            if (! std::isfinite (l.y[i])) { open = false; continue; }
            const Point<float> p { xFor (l.x[i]), yFor (l.y[i]) };
            if (graph.positions.size() > 0 && ! graph.overFrequency) // a switch has nothing in between
            {
                g.setColour (Theme::softInk.withAlpha (0.45f));
                g.fillRect (p.x - 0.75f, jmin (p.y, plot.getBottom()), 1.5f, std::abs (plot.getBottom() - p.y));
                dot (p.x, p.y, colour);
            }
            else if (open)                                          path.lineTo (p);
            else                                                    path.startNewSubPath (p);
            open = true;
        }
        g.setColour (colour);
        g.strokePath (path, PathStrokeType (2.5f, PathStrokeType::curved, PathStrokeType::rounded));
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

//==============================================================================
ScaleView::ScaleView() { addAndMakeVisible (label); }

void ScaleView::setReading (const NowReading& r, bool isSmall)
{
    reading = r;
    small = isSmall;
    label.setLines ({ { r.label, RichText::Style::soft } });
    repaint();
}

void ScaleView::resized() { label.setBounds (0, small ? 7 : 12, getWidth() - 110, 26); }

void ScaleView::paint (Graphics& g)
{
    const auto w = (float) getWidth(), base = (float) getHeight() - 7.0f;
    const auto number = Type::font (small ? 23.0f : 30.0f, Type::light, -0.03f), unit = Type::font (14.0f);
    const auto unitWidth = Type::width (unit, reading.unit);
    g.setColour (Theme::softInk);
    g.setFont (unit);
    const auto line = roundToInt (base) - (small ? 10 : 12);
    g.drawSingleLineText (reading.unit, roundToInt (w - unitWidth), line);
    g.setColour (Theme::ink);
    g.setFont (number);
    g.drawSingleLineText (reading.text, roundToInt (w - unitWidth - (reading.unit.isEmpty() ? 0.0f : 5.0f) - Type::width (number, reading.text)), line);

    g.setColour (Theme::accent.withAlpha (0.25f));
    g.fillRect (0.0f, base, w, 1.0f);
    g.setColour (Theme::accent.withAlpha (0.38f));
    for (int i = 0; i <= 10; ++i) g.fillRect (jmin (w - 1.0f, w * (float) i / 10.0f), base - 5.0f, 1.0f, 5.0f);

    const auto at = [&] (double v) { return w * (float) jlimit (0.0, 1.0, (v - reading.low) / jmax (1.0e-6, reading.high - reading.low)); };
    const auto from = at (reading.fromMiddle ? 0.0 : reading.low), to = at (reading.value);
    g.setColour (Theme::accent);
    g.fillRect (jmin (from, to), base - 0.5f, std::abs (to - from), 2.0f);
    const auto x = jlimit (4.0f, w - 4.0f, to);
    g.setColour (Theme::accent.withAlpha (0.10f)); g.fillEllipse (Rectangle<float> (22.0f, 22.0f).withCentre ({ x, base }).getIntersection ({ 0.0f, 0.0f, w, 100.0f }));
    g.setColour (Theme::accent.withAlpha (0.28f)); g.fillEllipse (Rectangle<float> (14.0f, 14.0f).withCentre ({ x, base }));
    g.setColour (Colours::white);                  g.fillEllipse (Rectangle<float> (8.0f, 8.0f).withCentre ({ x, base }));
}

void NameView::paint (Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const auto small = Type::font (26.0f, Type::light);
    const auto w = jmin (Type::width (small, value) + 2.0f, area.getWidth() * 0.55f);
    g.setColour (Theme::ink);
    g.setFont (small);
    g.drawText (value, area.withTrimmedLeft (area.getWidth() - w).withTrimmedBottom (4.0f), Justification::bottomRight, true);
    // Long names get smaller before they get cut
    const auto room = area.getWidth() - w - 14.0f;
    auto size = 44.0f;
    while (size > 24.0f && Type::width (Type::font (size, Type::light, -0.02f), name) > room) size -= 2.0f;
    g.setFont (Type::font (size, Type::light, -0.02f));
    g.drawText (name, area.withWidth (room), Justification::bottomLeft, true);
}

void CompareView::paint (Graphics& g)
{
    const auto font = Type::font (14.5f), bold = Type::font (14.5f, Type::semibold);
    const auto w = (float) getWidth(), numbers = jmax (Type::width (bold, expectedText), Type::width (bold, togetherText)) + 4.0f;
    const auto top = jmax (100.0, expected, together);
    const auto row = [&] (float y, const char* name, double v, const String& text, Colour c)
    {
        g.setColour (Theme::ink);
        g.setFont (font);
        g.drawText (name, Rectangle<float> (0.0f, y, 80.0f, 20.0f), Justification::centredLeft, false);
        g.setFont (bold);
        g.drawText (text, Rectangle<float> (w - numbers, y, numbers, 20.0f), Justification::centredRight, false);
        const Rectangle<float> bar (86.0f, y + 8.0f, w - 86.0f - numbers - 12.0f, 4.0f);
        g.setColour (Theme::button);
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (c);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) jlimit (0.0, 1.0, v / top)), 2.0f);
    };
    row (2.0f, "Expected", expected, expectedText, Theme::softInk);
    row (23.0f, "Together", together, togetherText, Theme::accent);
}

void NumbersView::paint (Graphics& g)
{
    float x = 0;
    for (auto& [number, what] : numbers)
    {
        const auto large = Type::font (56.0f, Type::light, -0.04f), small = Type::font (15.5f);
        g.setColour (Theme::ink);
        g.setFont (large);
        g.drawSingleLineText (number, roundToInt (x), 52);
        g.setColour (Theme::softInk);
        g.setFont (small);
        g.drawSingleLineText (what, roundToInt (x) + 2, 74);
        x += jmax (Type::width (large, number), Type::width (small, what)) + 44.0f;
    }
}

FactView::FactView (const String& n, const String& t) : name (n), text (std::vector<RichText::Line> { { t } }) { addAndMakeVisible (text); }

void FactView::paint (Graphics& g)
{
    g.fillAll (Colours::transparentBlack);
    g.setColour (Theme::line);
    g.fillRect (0, 0, getWidth(), 1);
    g.setColour (Theme::softInk);
    g.setFont (Type::font (15.5f));
    g.drawText (name, Rectangle<int> (0, 9, nameWidth - 8, 22), Justification::centredLeft, true);
}

//==============================================================================
Column::Column()
{
    setViewedComponent (&content, false);
    setScrollBarsShown (true, false);
    setScrollBarThickness (8);
}

void Column::clear()
{
    blocks.clear();
}

void Column::stack()
{
    const auto width = jmax (100, getWidth() - getScrollBarThickness() - 10);
    int y = 0;
    for (auto* b : blocks)
    {
        if (! b->isVisible()) continue;
        const auto h = b->heightFor (width);
        b->setBounds (0, y, width, h);
        y += h + b->gapAfter;
    }
    content.setSize (width, y + 4);
}
