// The "Sonar" look: colours, type, and how every control is drawn.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace Theme
{
using juce::Colour;
const Colour page { 0xff05090c }, deep { 0xff0a222a }, centre { 0xff12414a }, surface { 0xff0b1a20 }, ink { 0xffedf6f5 }, softInk { 0xffa3bcc0 },
             accent { 0xff8ff0e0 }, onAccent { 0xff04211d }, line { 0x268ff0e0 }, button { 0x1a8ff0e0 }, buttonOver { 0x338ff0e0 }, off { 0xff7d9599 }, warning { 0xffffb287 };
const std::array<Colour, 3> series { Colour (0xff8ff0e0), Colour (0xffffb287), Colour (0xffb9a7ff) };
}

namespace Type
{
enum Weight { light = 300, regular = 400, medium = 500, semibold = 600 };
juce::Font font (float size, Weight = regular, float tracking = 0.0f);   // size as in CSS
float width (const juce::Font&, const juce::String&);

// Keeps the font file open while the app runs; create one before any window
struct Library { Library(); ~Library(); };
}

// A button in one of the few shapes this app uses
class SonarButton : public juce::TextButton
{
public:
    enum class Role { normal, hot, tab, option, link };
    SonarButton (const juce::String& text, Role r = Role::normal) : TextButton (text), role (r) { setMouseCursor (juce::MouseCursor::PointingHandCursor); setBufferedToImage (true); }
    int idealWidth() const;
    void paintButton (juce::Graphics&, bool over, bool down) override;
    void focusGained (FocusChangeType) override;
    void focusLost (FocusChangeType) override;

private:
    juce::Font getFont() const;
    Role role;
    bool ring = false; // only shown when reached with the keyboard
};

class SonarLook final : public juce::LookAndFeel_V4
{
public:
    SonarLook();

    void drawComboBox (juce::Graphics&, int w, int h, bool, int, int, int, int, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label& l) override                     { l.setBounds ({}); }
    void drawComboBoxTextWhenNothingSelected (juce::Graphics&, juce::ComboBox&, juce::Label&) override {}
    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu (juce::ComboBox&, juce::Label&) override;
    void drawPopupMenuBackground (juce::Graphics&, int w, int h) override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>&, bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                            const juce::String& text, const juce::String& shortcut, const juce::Drawable*, const juce::Colour*) override;
    void getIdealPopupMenuItemSize (const juce::String&, bool isSeparator, int standardHeight, int& w, int& h) override;
    int getPopupMenuBorderSize() override                                                   { return 6; }

    void drawLinearSlider (juce::Graphics&, int x, int y, int w, int h, float pos, float, float, juce::Slider::SliderStyle, juce::Slider&) override;
    int getSliderThumbRadius (juce::Slider&) override                                       { return 8; }
    juce::Label* createSliderTextBox (juce::Slider&) override;

    int getDefaultScrollbarWidth() override                                                 { return 8; }
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int start, int size, bool over, bool down) override;
    void drawProgressBar (juce::Graphics&, juce::ProgressBar&, int w, int h, double progress, const juce::String&) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String&, juce::Point<int>, juce::Rectangle<int>) override;
    void drawTooltip (juce::Graphics&, const juce::String&, int w, int h) override;
    juce::Font getLabelFont (juce::Label&) override;
};

// The app's name with its magnifying glass
class TitleView final : public juce::Component
{
public:
    TitleView() { setBufferedToImage (true); setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override;
};
