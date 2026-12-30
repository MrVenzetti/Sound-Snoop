#include "Look.h"
#include <BinaryData.h>

using namespace juce;

//==============================================================================
namespace
{
std::map<int, Typeface::Ptr> faces;

TextLayout tipLayout (const String& text, float width)
{
    AttributedString s;
    s.setWordWrap (AttributedString::byWord);
    s.setLineSpacing (3.0f);
    s.append (text, Type::font (14.5f), Colour (0xff0d0f12));
    TextLayout l;
    l.createLayoutWithBalancedLineLengths (s, width);
    return l;
}

// A sound's label is "Drums: good for hearing ...": its name, and what it's good for. Other labels are only a name
struct SplitLabel
{
    explicit SplitLabel (const String& text)
        : name (text.upToFirstOccurrenceOf (": ", false, false)), use (text.fromFirstOccurrenceOf (": ", false, false)), two (text.contains (": ")) {}
    String name, use;
    bool two;
};
}

Type::Library::Library()
{
    const auto base = Typeface::createSystemTypefaceFor (BinaryData::LibreFranklinVariable_ttf, BinaryData::LibreFranklinVariable_ttfSize);
    for (auto w : { light, regular, medium, semibold })
    {
        const FontVariableSetting setting ("wght", (float) w);
        faces[w] = base->cloneWithVariableSettings ({ &setting, 1 });
    }
}

Type::Library::~Library() { faces.clear(); }

Font Type::font (float size, Weight w, float tracking)
{
    const auto f = faces.find (w);
    return Font (f != faces.end() ? FontOptions (f->second).withPointHeight (size).withKerningFactor (tracking) : FontOptions (size));
}

float Type::width (const Font& f, const String& t) { return GlyphArrangement::getStringWidth (f, t); }

//==============================================================================
Font SonarButton::getFont() const
{
    return role == Role::tab ? Type::font (18.0f) : role == Role::link ? Type::font (15.5f) : Type::font (15.5f, Type::medium);
}

int SonarButton::idealWidth() const
{
    return (int) std::ceil (Type::width (getFont(), getButtonText())) + (role == Role::normal || role == Role::hot ? 32 : 0);
}

void SonarButton::focusGained (FocusChangeType c) { ring = c == focusChangedByTabKey; TextButton::focusGained (c); repaint(); }
void SonarButton::focusLost (FocusChangeType c)   { ring = false; TextButton::focusLost (c); repaint(); }

void SonarButton::paintButton (Graphics& g, bool over, bool)
{
    const auto area = getLocalBounds().toFloat();
    const auto on = getToggleState();
    const auto enabled = isEnabled();
    auto textColour = Theme::ink;
    if (role == Role::normal || role == Role::hot)
    {
        auto back = on ? Theme::ink : over && enabled ? Theme::buttonOver : Theme::button;
        if (on) textColour = Theme::page;
        if (role == Role::hot && enabled) { back = over ? Theme::accent.interpolatedWith (Colours::white, 0.25f) : Theme::accent; textColour = Theme::onAccent; }
        if (! enabled) { back = Theme::button; textColour = Theme::off; }
        g.setColour (back);
        g.fillRoundedRectangle (area, 8.0f);
    }
    else
    {
        textColour = ! enabled ? Theme::off : on || over ? Theme::ink : Theme::softInk;
        const auto w = Type::width (getFont(), getButtonText());
        g.setColour (on ? Theme::accent : role == Role::link ? Theme::softInk.withAlpha (0.5f) : Colours::transparentBlack);
        g.fillRect (area.getX(), area.getBottom() - (role == Role::link ? 5.0f : 3.0f), w, role == Role::link ? 1.0f : role == Role::tab ? 1.5f : 2.0f);
    }
    g.setColour (textColour);
    g.setFont (getFont());
    g.drawText (getButtonText(), area, role == Role::normal || role == Role::hot ? Justification::centred : Justification::centredLeft, false);
    if (ring) { g.setColour (Theme::accent); g.drawRoundedRectangle (area.reduced (1.0f), 7.0f, 2.0f); }
}

//==============================================================================
SonarLook::SonarLook()
{
    const std::pair<int, Colour> palette[]
    {
        { ResizableWindow::backgroundColourId, Theme::page }, { DialogWindow::backgroundColourId, Theme::surface },
        { Label::textColourId, Theme::ink }, { Label::textWhenEditingColourId, Theme::ink }, { Label::backgroundWhenEditingColourId, Theme::surface }, { Label::outlineWhenEditingColourId, Theme::accent },
        { PopupMenu::backgroundColourId, Theme::surface }, { PopupMenu::textColourId, Theme::ink }, { PopupMenu::highlightedBackgroundColourId, Theme::accent }, { PopupMenu::highlightedTextColourId, Theme::onAccent },
        { TextEditor::backgroundColourId, Theme::surface }, { TextEditor::textColourId, Theme::ink }, { TextEditor::outlineColourId, Colours::transparentBlack }, { TextEditor::focusedOutlineColourId, Colours::transparentBlack },
        { TextEditor::highlightColourId, Theme::accent.withAlpha (0.35f) }, { TextEditor::highlightedTextColourId, Theme::ink }, { CaretComponent::caretColourId, Theme::accent },
        { Slider::textBoxTextColourId, Theme::ink }, { Slider::textBoxOutlineColourId, Colours::transparentBlack }, { Slider::textBoxBackgroundColourId, Colours::transparentBlack }, { Slider::textBoxHighlightColourId, Theme::accent.withAlpha (0.35f) },
        { ScrollBar::thumbColourId, Colour (0xff2f5159) }, { TooltipWindow::textColourId, Colour (0xff0d0f12) },
        { AlertWindow::backgroundColourId, Theme::surface }, { AlertWindow::textColourId, Theme::ink },
    };
    for (auto& [id, c] : palette) setColour (id, c);
}

Font SonarLook::getLabelFont (Label& l) { return l.getFont(); }

// The name in bold with its use underneath
void SonarLook::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
{
    const auto area = Rectangle<float> (0, 0, (float) w, (float) h);
    const auto over = box.isEnabled() && box.isMouseOver (true);
    g.setColour (over ? Theme::buttonOver : Theme::button);
    g.fillRoundedRectangle (area, 8.0f);
    if (box.hasKeyboardFocus (true) && box.isPopupActive()) { g.setColour (Theme::accent); g.drawRoundedRectangle (area.reduced (0.75f), 8.0f, 1.5f); }

    const auto empty = box.getText().isEmpty();
    const auto text = empty ? box.getTextWhenNothingSelected() : box.getText();
    const SplitLabel label (text);
    auto inner = area.reduced (14.0f, 0.0f).withTrimmedRight (20.0f);
    g.setColour (box.isEnabled() ? Theme::ink : Theme::off);
    g.setFont (Type::font (15.5f, Type::semibold));
    if (label.use.isEmpty())
        g.drawText (label.name, inner, Justification::centredLeft, true);
    else
    {
        inner = inner.withSizeKeepingCentre (inner.getWidth(), 37.0f);
        g.drawText (label.name, inner.removeFromTop (19.0f), Justification::centredLeft, true);
        g.setColour (box.isEnabled() ? Theme::softInk : Theme::off);
        g.setFont (Type::font (13.5f));
        g.drawText (label.use, inner, Justification::centredLeft, true);
    }
    Path arrow;
    const auto x = area.getRight() - 20.0f, y = area.getCentreY() - 2.0f;
    arrow.startNewSubPath (x - 4.5f, y);
    arrow.lineTo (x, y + 4.5f);
    arrow.lineTo (x + 4.5f, y);
    g.setColour (box.isEnabled() ? Theme::ink : Theme::off);
    g.strokePath (arrow, PathStrokeType (1.6f));
}

PopupMenu::Options SonarLook::getOptionsForComboBoxPopupMenu (ComboBox& box, Label& label)
{
    return LookAndFeel_V4::getOptionsForComboBoxPopupMenu (box, label).withTargetComponent (&box).withStandardItemHeight (0);
}

void SonarLook::drawPopupMenuBackground (Graphics& g, int w, int h)
{
    g.fillAll (Theme::surface);
    g.setColour (Theme::accent.withAlpha (0.35f));
    g.drawRect (0, 0, w, h, 1);
}

void SonarLook::getIdealPopupMenuItemSize (const String& text, bool isSeparator, int, int& w, int& h)
{
    const SplitLabel label (text);
    h = isSeparator ? 9 : label.two ? 48 : 34;
    w = 28 + (int) std::ceil (jmax (Type::width (Type::font (15.5f, Type::medium), label.name), label.two ? Type::width (Type::font (13.5f), label.use) : 0.0f));
}

void SonarLook::drawPopupMenuItem (Graphics& g, const Rectangle<int>& area, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool, const String& text, const String&, const Drawable*, const Colour*)
{
    if (isSeparator) { g.setColour (Theme::line); g.fillRect (area.withSizeKeepingCentre (area.getWidth() - 12, 1)); return; }
    const auto box = area.toFloat().reduced (6.0f, 1.0f);
    if (isTicked || isHighlighted)
    {
        g.setColour (isTicked ? Theme::accent : Theme::buttonOver);
        g.fillRoundedRectangle (box, 6.0f);
    }
    const auto ink = ! isActive ? Theme::off : isTicked ? Theme::onAccent : Theme::ink;
    auto inner = box.reduced (10.0f, 0.0f);
    const SplitLabel label (text);
    g.setColour (ink);
    g.setFont (Type::font (15.5f, Type::medium));
    if (! label.two) { g.drawText (text, inner, Justification::centredLeft, true); return; }
    inner = inner.withSizeKeepingCentre (inner.getWidth(), 38.0f);
    g.drawText (label.name, inner.removeFromTop (20.0f), Justification::centredLeft, true);
    g.setColour (isTicked ? ink : Theme::softInk);
    g.setFont (Type::font (13.5f));
    g.drawText (label.use, inner, Justification::centredLeft, true);
}

void SonarLook::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float, float, Slider::SliderStyle, Slider&)
{
    const auto middle = (float) y + (float) h * 0.5f;
    g.setColour (Theme::ink);
    g.fillRect ((float) x, middle - 0.75f, (float) w, 1.5f);
    g.setColour (Theme::deep);                                  // a small gap in the line around the handle
    g.fillEllipse (Rectangle<float> (24.0f, 24.0f).withCentre ({ pos, middle }));
    g.setColour (Theme::ink);
    g.fillEllipse (Rectangle<float> (16.0f, 16.0f).withCentre ({ pos, middle }));
}

Label* SonarLook::createSliderTextBox (Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (Type::font (14.0f));
    l->setJustificationType (Justification::centredRight);
    l->setBorderSize ({ 0, 0, 0, 0 });
    return l;
}

void SonarLook::drawScrollbar (Graphics& g, ScrollBar&, int x, int y, int w, int h, bool vertical, int start, int size, bool over, bool down)
{
    if (size <= 0) return;
    const auto r = vertical ? Rectangle<int> (x, start, w, size) : Rectangle<int> (start, y, size, h);
    g.setColour (over || down ? Colour (0xff4a7a83) : Colour (0xff2f5159));
    g.fillRoundedRectangle (r.toFloat().reduced (vertical ? 1.5f : 0.0f, vertical ? 0.0f : 1.5f), 2.5f);
}

void SonarLook::drawProgressBar (Graphics& g, ProgressBar&, int w, int h, double progress, const String&)
{
    const auto line = Rectangle<float> (0.0f, (float) h * 0.5f - 1.5f, (float) w, 3.0f);
    g.setColour (Theme::buttonOver);
    g.fillRoundedRectangle (line, 1.5f);
    g.setColour (Theme::accent);
    g.fillRoundedRectangle (line.withWidth ((float) w * (float) jlimit (0.0, 1.0, progress)), 1.5f);
}

Rectangle<int> SonarLook::getTooltipBounds (const String& text, Point<int> p, Rectangle<int> screen)
{
    const auto l = tipLayout (text, 290.0f);
    const auto w = (int) std::ceil (l.getWidth()) + 28, h = (int) std::ceil (l.getHeight()) + 20;
    return Rectangle<int> (p.x > screen.getCentreX() ? p.x - (w + 12) : p.x + 24, p.y > screen.getCentreY() ? p.y - (h + 6) : p.y + 6, w, h).constrainedWithin (screen);
}

void SonarLook::drawTooltip (Graphics& g, const String& text, int w, int h)
{
    g.fillAll (Colour (0xfff4f6f8));
    tipLayout (text, 290.0f).draw (g, Rectangle<int> (w, h).toFloat().reduced (14.0f, 10.0f));
}

//==============================================================================
static void drawLogo (Graphics& g, Rectangle<float> r)
{
    const Graphics::ScopedSaveState state (g);
    g.addTransform (AffineTransform::scale (r.getWidth() / 48.0f, r.getHeight() / 48.0f).translated (r.getX(), r.getY()));
    const auto circle = [] (float radius) { return Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre ({ 19.0f, 19.0f }); };
    g.setColour (Theme::accent);
    g.drawEllipse (circle (13.0f), 2.8f);
    Path handle;
    handle.startNewSubPath (29.0f, 29.0f);
    handle.lineTo (43.0f, 43.0f);
    g.strokePath (handle, PathStrokeType (3.4f, PathStrokeType::curved, PathStrokeType::rounded));
    g.fillEllipse (circle (2.4f));
    g.setColour (Theme::accent.withAlpha (0.6f));
    g.drawEllipse (circle (7.5f), 1.5f);
}

void TitleView::paint (Graphics& g)
{
    const auto font = Type::font (21.0f, Type::semibold, -0.02f);
    const auto area = getLocalBounds().toFloat();
    g.setColour (Theme::ink);
    g.setFont (font);
    g.drawText ("Sound Snoop", area, Justification::centredLeft, false);
    drawLogo (g, Rectangle<float> (22.0f, 22.0f).withCentre ({ Type::width (font, "Sound Snoop") + 20.0f, area.getCentreY() }));
}
