#include "ExplanationView.h"

using namespace juce;
using Style = RichText::Style;

ExplanationView::ExplanationView()
{
    setViewedComponent (&content, false);
    setScrollBarsShown (true, false);
}

void ExplanationView::setScan (const FinishedScan& s, bool pluginWasUpdated)
{
    scan = s;
    updated = pluginWasUpdated;
    rebuild();
    setViewPosition (0, 0);
}

void ExplanationView::setMessage (const String& m)
{
    scan = {};
    message = m;
    rebuild();
}

void ExplanationView::setShow (Show s)
{
    if (s == show) return;
    show = s;
    rebuild();
}

void ExplanationView::setCurrentValues (const std::vector<float>& v)
{
    values = v;
    for (auto& [knob, graph] : graphs)
        if (isPositiveAndBelow (knob, (int) values.size())) graph->setCurrentPosition (values[(size_t) knob] * 100.0);
}

RichText& ExplanationView::addText (std::vector<RichText::Line> lines)
{
    auto* t = new RichText();
    t->setLines (std::move (lines));
    blocks.add (t);
    texts.push_back (t);
    content.addAndMakeVisible (t);
    return *t;
}

void ExplanationView::rebuild()
{
    graphs.clear();
    texts.clear();
    blocks.clear();

    if (scan.explanation == nullptr)
    {
        if (message.isNotEmpty()) addText ({ { message } });
        stack();
        return;
    }
    const auto& e = *scan.explanation;
    const auto& r = *scan.result;

    std::vector<RichText::Line> top;
    for (auto& w : e.warnings)     top.push_back ({ w, Style::warning, "Warning:" });
    if (updated)                   top.push_back ({ "The plugin file has changed since this scan. Press Scan again.", Style::warning, "Warning:" });
    if (scan.note.isNotEmpty())    top.push_back ({ scan.note, Style::warning, "Note:" });
    top.push_back ({ e.startGlance, Style::body, "Starting settings" });
    if (show.details)
        for (auto& f : e.beforeTouching) if (! f.tiny) top.push_back ({ f.text, Style::bullet });
    if (show.tiny)
        for (auto& f : e.beforeTouching) if (f.tiny) top.push_back ({ f.text, Style::bullet, "Tiny:" });
    addText (top);

    for (auto& k : e.knobs)
    {
        std::vector<RichText::Line> lines { { k.glance, Style::body, k.name } };
        if (show.details)
        {
            lines.push_back ({ k.title.fromFirstOccurrenceOf (k.name, false, false).trim().trimCharactersAtStart ("(").trimCharactersAtEnd (")"), Style::small, "Range:" });
            for (auto& f : k.findings) if (! f.tiny) lines.push_back ({ f.text, Style::bullet });
            if (k.effects.isNotEmpty()) lines.push_back ({ k.effects, Style::small, "Effects involved:" });
            for (auto& n : k.notes) lines.push_back ({ n, Style::small, "Note:" });
        }
        if (show.tiny)
        {
            bool any = false;
            for (auto& f : k.findings) if (f.tiny) { lines.push_back ({ f.text, Style::bullet, "Tiny:" }); any = true; }
            for (auto& v : k.withinVariation) { lines.push_back ({ v, Style::bullet, "Tiny:" }); any = true; }
            if (! any) lines.push_back ({ "No tiny changes found.", Style::small });
        }
        addText (lines);
        if (show.graphs)
            for (auto& g : graphsFor (r, k, show.tiny))
            {
                auto* view = new GraphView (g);
                blocks.add (view);
                graphs.push_back ({ k.knob, view });
                content.addAndMakeVisible (view);
            }
    }

    std::vector<RichText::Line> end;
    const auto& together = show.details ? e.together : e.togetherGlance;
    if (e.knobs.size() > 1)
    {
        end.push_back ({ "Together", Style::heading });
        for (auto& s : together) end.push_back ({ s, Style::bullet });
        if (together.isEmpty()) end.push_back ({ "No knobs found that do something special together." });
    }
    end.push_back ({ "About this scan", Style::heading });
    if (e.basis.isNotEmpty())         end.push_back ({ e.basis, Style::small });
    if (e.repeatability.isNotEmpty()) end.push_back ({ e.repeatability, Style::small });
    if (! e.skippedNames.isEmpty() && ! show.details) end.push_back ({ e.skippedNames.joinIntoString (", ") + ". Press Details to see why.", Style::small, "Not tested:" });
    if (show.details)
    {
        for (auto& s : e.skipped) end.push_back ({ s, Style::small, "Not tested:" });
        for (auto& n : e.notes)   end.push_back ({ n, Style::small });
    }
    else if (e.knobs.size() > 1)
        end.push_back ({ "Effects that need three or more knobs at once may be missed.", Style::small });
    const auto when = Time::fromISO8601 (r.date);
    end.push_back ({ when.formatted ("%d %b %Y, %H:%M") + ". " + String (r.tests) + " tests in " + String (roundToInt (r.seconds)) + " s.", Style::small, "Scanned:" });
    addText (end);

    stack();
    setCurrentValues (std::vector<float> (values));
}

void ExplanationView::resized()
{
    Viewport::resized();
    stack();
}

void ExplanationView::stack()
{
    const auto width = jmax (100, getWidth() - getScrollBarThickness() - 6);
    int y = 0;
    for (auto* b : blocks)
    {
        const auto isGraph = dynamic_cast<GraphView*> (b) != nullptr;
        const auto h = b->heightFor (width);
        b->setBounds (0, y, width, h);
        y += h + (isGraph ? 8 : 4);
    }
    content.setSize (width, y + 8);
}

String ExplanationView::getPlainText() const
{
    StringArray a;
    for (auto* t : texts) a.add (t->getPlainText());
    return a.joinIntoString ("\n");
}
