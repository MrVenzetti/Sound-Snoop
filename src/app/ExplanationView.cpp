#include "ExplanationView.h"
#include "Plain.h"

using namespace juce;
using Style = RichText::Style;

//==============================================================================
// All settings by name, each with a small dial that shows where it is
class ExplanationView::Names final : public Component
{
public:
    std::function<void (int)> onPick;

    void setSettings (const std::vector<SettingExplanation>& list, const ScanResult& r)
    {
        buttons.clear();
        for (auto& k : list)
        {
            auto* b = buttons.add (new Pick (k.name, k.setting, r.settings[(size_t) k.setting].isSwitch));
            b->onClick = [this, n = k.setting] { if (onPick) onPick (n); };
            addAndMakeVisible (b);
        }
        resized(); // the size may stay the same while the buttons are new
    }

    void setValues (const std::vector<float>& v)
    {
        for (auto* b : buttons)
            if (isPositiveAndBelow (b->setting, (int) v.size()) && ! approximatelyEqual (std::exchange (b->value, v[(size_t) b->setting]), v[(size_t) b->setting])) b->repaint();
    }

    Rectangle<int> select (int setting)
    {
        Rectangle<int> place;
        for (auto* b : buttons)
        {
            b->setToggleState (b->setting == setting, dontSendNotification);
            if (b->setting == setting) place = b->getBounds();
        }
        return place;
    }

    int heightFor (int width) const { const auto c = columns (width); return ((int) buttons.size() + c - 1) / c * rowHeight; }

    void resized() override
    {
        const auto c = columns (getWidth()), w = getWidth() / c;
        for (int i = 0; i < buttons.size(); ++i) buttons[i]->setBounds (i % c * w, i / c * rowHeight, w - 4, rowHeight - 4);
    }

    static constexpr int rowHeight = 42;

private:
    static int columns (int width) { return jlimit (2, 6, width / 110); }

    struct Pick final : public Button
    {
        Pick (const String& n, int k, bool s) : Button (n), setting (k), isSwitch (s) { setMouseCursor (MouseCursor::PointingHandCursor); setTooltip ({}); }

        void paintButton (Graphics& g, bool over, bool) override
        {
            const auto on = getToggleState();
            const auto area = getLocalBounds().toFloat();
            g.setColour (on ? Theme::accent : over || hasKeyboardFocus (false) ? Theme::button : Colours::transparentBlack);
            g.fillRoundedRectangle (area, 8.0f);
            g.setColour (on ? Theme::onAccent : over ? Theme::ink : Theme::softInk);
            const Point<float> c (20.0f, area.getCentreY());
            g.drawEllipse (Rectangle<float> (20.0f, 20.0f).withCentre (c), 1.5f);
            const auto angle = degreesToRadians (isSwitch ? -45.0f + 90.0f * value : -135.0f + 270.0f * value);
            g.drawLine ({ c, c.getPointOnCircumference (7.5f, angle) }, 1.6f);
            const auto words = area.withTrimmedLeft (38.0f).withTrimmedRight (4.0f);
            auto size = 14.5f;
            if (getName().containsChar (' ') && Type::width (Type::font (size, Type::medium), getName()) > words.getWidth()) size = 13.0f; // two rows
            g.setFont (Type::font (size, Type::medium));
            g.drawFittedText (getName(), words.toNearestInt(), Justification::centredLeft, 2, 0.8f);
        }

        const int setting;
        const bool isSwitch;
        float value = 0;
    };

    OwnedArray<Pick> buttons;
};

//==============================================================================
ExplanationView::ExplanationView() : names (std::make_unique<Names>())
{
    for (int i = 0; i < 4; ++i)
    {
        tabs[(size_t) i].onClick = [this, i] { setTab ((Tab) i); };
        addChildComponent (tabs[(size_t) i]);
    }
    for (auto t : { settings, together, about }) tabs[(size_t) t].setVisible (true);
    names->onPick = [this] (int k) { selectSetting (k); };
    names->setBufferedToImage (true);
    namesView.setViewedComponent (names.get(), false);
    namesView.setScrollBarsShown (true, false);
    addChildComponent (namesView);
    addAndMakeVisible (column);
    tabs[settings].setToggleState (true, dontSendNotification);
}

ExplanationView::~ExplanationView() = default;

void ExplanationView::setScan (const FinishedScan& s, bool pluginWasUpdated)
{
    const auto samePlugin = s.pluginPath == scan.pluginPath;
    scan = s;
    updated = pluginWasUpdated;
    names->setSettings (scan.explanation->settings, *scan.result);
    if (! samePlugin || selected() == nullptr) setting = scan.explanation->settings.empty() ? -1 : scan.explanation->settings.front().setting;
    names->select (setting);
    names->setValues (values);
    resized();
    rebuild (true);
}

void ExplanationView::setMessage (const String& m)
{
    scan = {};
    setting = -1;
    message = m;
    resized();
    rebuild (true);
}

void ExplanationView::setShow (Show s)
{
    if (s == show) return;
    show = s;
    rebuild (false);
}

void ExplanationView::setTab (Tab t)
{
    if (t == now && nowPanel == nullptr) t = settings;
    for (int i = 0; i < 4; ++i) tabs[(size_t) i].setToggleState (i == t, dontSendNotification);
    if (std::exchange (tab, t) == t) return;
    resized();
    rebuild (true);
}

void ExplanationView::setNowPanel (Component* c)
{
    if (nowPanel == c) return;
    if (nowPanel != nullptr) removeChildComponent (nowPanel);
    nowPanel = c;
    tabs[now].setVisible (c != nullptr);
    if (c != nullptr) addAndMakeVisible (c);
    setTab (c != nullptr ? now : tab == now ? settings : tab);
    resized();
}

void ExplanationView::selectSetting (int k)
{
    if (scan.explanation == nullptr || k == setting) return;
    if (std::none_of (scan.explanation->settings.begin(), scan.explanation->settings.end(), [k] (auto& x) { return x.setting == k; })) return;
    setting = k;
    const auto place = names->select (k);
    if (place.getY() < namesView.getViewPositionY() || place.getBottom() > namesView.getViewPositionY() + namesView.getHeight())
        namesView.setViewPosition (0, jmax (0, place.getY() - Names::rowHeight));
    rebuildSoon (true);
}

void ExplanationView::setCurrentValues (const std::vector<float>& v, const StringArray& t)
{
    values = v;
    texts = t;
    names->setValues (values);
    if (isPositiveAndBelow (setting, (int) values.size()))
    {
        for (auto* g : graphs) g->setCurrentPosition (values[(size_t) setting] * 100.0);
        if (nameView != nullptr) nameView->setValue (texts[setting]);
    }
}

const SettingExplanation* ExplanationView::selected() const
{
    if (scan.explanation != nullptr)
        for (auto& k : scan.explanation->settings) if (k.setting == setting) return &k;
    return nullptr;
}

//==============================================================================
ExplanationView::Lines ExplanationView::warnings() const
{
    Lines l;
    for (auto& w : scan.explanation->warnings) l.push_back ({ w, Style::warning, "Warning:" });
    if (updated)                               l.push_back ({ "The plugin file has changed since this scan. Press Scan again.", Style::warning, "Warning:" });
    if (scan.note.isNotEmpty())                l.push_back ({ scan.note, Style::warning, "Note:" });
    return l;
}

// The first line is the overview; Details and Tiny changes add the rest
ExplanationView::Lines ExplanationView::settingLines (const SettingExplanation& k) const
{
    Lines lines { { k.glance, Style::soft, k.name } };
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
    return lines;
}

ExplanationView::Lines ExplanationView::togetherLines() const
{
    const auto& e = *scan.explanation;
    Lines l;
    for (auto& s : show.details ? e.together : e.togetherGlance) l.push_back ({ s });
    if (l.empty()) l.push_back ({ "No settings found that do something special together." });
    return l;
}

std::vector<std::pair<String, String>> ExplanationView::facts() const
{
    const auto& e = *scan.explanation;
    const auto& r = *scan.result;
    std::vector<std::pair<String, String>> f;
    if (e.repeatability.isNotEmpty()) f.push_back ({ "Repeatable", e.repeatability });
    if (e.basis.isNotEmpty())         f.push_back ({ "Measured", e.basis });
    if (! e.skippedNames.isEmpty() && ! show.details) f.push_back ({ "Not tested", e.skippedNames.joinIntoString (", ") + ". Press Details to see why." });
    if (e.settings.size() > 1 && ! show.details)         f.push_back ({ "May be missed", "Effects that need three or more settings at once may be missed." });
    f.push_back ({ "Starting settings", e.startGlance });
    f.push_back ({ "Scanned", Time::fromISO8601 (r.date).formatted ("%d %b %Y, %H:%M") + "." });
    return f;
}

//==============================================================================
void ExplanationView::rebuildSoon (bool toTop) // a click must not delete the button it came from
{
    MessageManager::callAsync ([safe = SafePointer (this), toTop] { if (safe != nullptr) safe->rebuild (toTop); });
}

void ExplanationView::rebuild (bool toTop)
{
    const auto before = column.getViewPositionY();
    graphs.clear();
    nameView = nullptr;
    column.clear();
    const auto text = [this] (Lines l, int gap = 4) -> RichText& { return column.add (new RichText (std::move (l)), gap); };

    if (scan.explanation == nullptr)
    {
        if (message.isNotEmpty()) text ({ { message, Style::lead } });
    }
    else
    {
        const auto& e = *scan.explanation;
        if (const auto w = warnings(); ! w.empty()) text (w, 14);

        if (tab == together)
        {
            const auto lines = togetherLines();
            for (size_t i = 0; i < lines.size(); ++i)
            {
                if (i > 0) column.add (new RuleView(), 12);
                const auto& line = lines[i].text;
                text ({ { line } }, 4);
                // "A + B: 30% THD" and its full sentence "... than the two separate changes predict: 30% instead of about 21%."
                const auto pair = line.upToLastOccurrenceOf (": ", false, false);
                for (auto& full : e.together)
                {
                    if (! full.contains (" separate changes predict: ") || ! (full == line || (pair.contains (" + ") && full.startsWith ("With " + pair.replace (" + ", " and ") + " together,")))) continue;
                    const auto numbers = full.fromFirstOccurrenceOf (" separate changes predict: ", false, false).trimCharactersAtEnd (".");
                    const auto both = numbers.upToFirstOccurrenceOf (" instead of about ", false, false), expected = numbers.fromFirstOccurrenceOf (" instead of about ", false, false);
                    column.add (new CompareView (expected.getDoubleValue(), both.getDoubleValue(), expected, both), 4);
                    break;
                }
            }
        }
        else if (tab == about)
        {
            column.add (new NumbersView ({ { String (scan.result->tests), "tests" }, { String (roundToInt (scan.result->seconds)) + " s", "to run them" } }), 6);
            for (auto& [name, fact] : facts()) column.add (new FactView (name, fact), 4);
            Lines more;
            if (show.details)
            {
                for (auto& f : e.beforeTouching) if (! f.tiny) more.push_back ({ f.text, Style::bullet });
                for (auto& s : e.skipped) more.push_back ({ s, Style::small, "Not tested:" });
                for (auto& n : e.notes)   more.push_back ({ n, Style::small });
            }
            if (show.tiny)
                for (auto& f : e.beforeTouching) if (f.tiny) more.push_back ({ f.text, Style::bullet, "Tiny:" });
            if (! more.empty()) text (more);
        }
        else if (const auto* k = selected())
        {
            nameView = &column.add (new NameView (k->name, isPositiveAndBelow (setting, texts.size()) ? texts[setting] : String()), 4);
            auto lines = settingLines (*k);
            lines.front().lead.clear();
            const auto plain = Plain::setting (*scan.result, *k);
            if (lines.front().text + "." == plain) lines.erase (lines.begin()); // not twice the same
            text ({ { plain, Style::lead } }, 2);
            const auto rest = lines.empty() ? Lines() : Lines (lines.begin() + (lines.front().style == Style::soft ? 1 : 0), lines.end());
            if (! lines.empty() && lines.front().style == Style::soft) text ({ lines.front() }, 12);
            if (show.graphs)
                for (auto& g : graphsFor (*scan.result, *k, show.tiny))
                    graphs.push_back (&column.add (new GraphView (g), 12));
            if (! rest.empty()) text (rest);
        }
    }
    column.stack();
    column.setViewPosition (0, toTop ? 0 : before);
    setCurrentValues (std::vector<float> (values), StringArray (texts));
}

void ExplanationView::resized()
{
    auto area = getLocalBounds();
    auto row = area.removeFromTop (44);
    int shown = 0, used = 0;
    for (auto& t : tabs) if (t.isVisible()) { ++shown; used += t.idealWidth() + 2; }
    const auto gap = jlimit (6, 24, (row.getWidth() - used) / jmax (1, shown - 1)); // closer only when a narrow window would cut a tab off
    for (auto& t : tabs)
        if (t.isVisible()) { t.setBounds (row.removeFromLeft (t.idealWidth() + 2).withSizeKeepingCentre (t.idealWidth() + 2, 36)); row.removeFromLeft (gap); }
    area.removeFromTop (14);

    const auto showNow = tab == now && nowPanel != nullptr;
    if (nowPanel != nullptr) { nowPanel->setVisible (showNow); nowPanel->setBounds (area); }
    column.setVisible (! showNow);
    const auto showNames = tab == settings && scan.explanation != nullptr && ! scan.explanation->settings.empty();
    namesView.setVisible (showNames);
    if (showNames)
    {
        const auto width = area.getWidth() - 14, wanted = names->heightFor (width);
        names->setSize (width, wanted);
        namesView.setBounds (area.removeFromTop (jmin (wanted, Names::rowHeight * 4 + Names::rowHeight / 2)));
        area.removeFromTop (10);
    }
    column.setBounds (area);
}

String ExplanationView::getPlainText() const
{
    if (scan.explanation == nullptr) return message;
    auto all = warnings();
    const auto add = [&] (const Lines& l) { all.insert (all.end(), l.begin(), l.end()); };
    for (auto& k : scan.explanation->settings) { add (settingLines (k)); all.push_back ({ Plain::setting (*scan.result, k) }); }
    add (togetherLines());
    for (auto& [name, fact] : facts()) all.push_back ({ fact, Style::body, name + ":" });
    return RichText::toPlainText (all);
}

int ExplanationView::getNumGraphs() const
{
    if (scan.explanation == nullptr || ! show.graphs) return 0;
    size_t n = 0;
    for (auto& k : scan.explanation->settings) n += graphsFor (*scan.result, k, show.tiny).size();
    return (int) n;
}
