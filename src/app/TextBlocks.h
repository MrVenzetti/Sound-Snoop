// The pieces the screen is made of: text whose technical terms explain themselves under the mouse, graphs, scales and other parts of a column.
#pragma once

#include "../scan/Explain.h"
#include "Look.h"

// Anything that can be stacked in a column
class Block : public juce::Component
{
public:
    virtual int heightFor (int width) = 0;
    int gapAfter = 4;
};

class RichText final : public Block, public juce::TooltipClient
{
public:
    enum class Style { heading, body, bullet, small, warning, title, lead, soft, key, status };
    struct Line
    {
        juce::String text;
        Style style = Style::body;
        juce::String lead = {};              // bold start of the line, such as a setting's name; no hover meanings
        juce::Colour swatch = {};            // a colour key in front, for graphs
        bool sameRow = false;                // goes on behind the line before it, if there's room
    };

    RichText() = default;
    explicit RichText (std::vector<Line> l)  { setLines (std::move (l)); }
    bool setLines (std::vector<Line>);       // true = its height may have changed
    juce::String getPlainText() const;
    static juce::String toPlainText (const std::vector<Line>&);

    int heightFor (int width) override;
    void paint (juce::Graphics&) override;
    void resized() override                  { layOut (getWidth()); }
    juce::String getTooltip() override       { return getMeaningAt (getMouseXYRelative().toFloat()); }
    juce::String getMeaningAt (juce::Point<float>) const;

    juce::Colour rules;                      // a line above and below, if set

private:
    struct Run { juce::String text; float x = 0, y = 0, w = 0; int term = -1, line = 0; bool lead = false, underline = false; };
    void layOut (int width);
    static juce::Font fontFor (Style, bool lead);

    std::vector<Line> lines;
    std::vector<Run> runs;
    std::vector<std::pair<int, int>> spans;  // top and bottom of each line
    std::vector<juce::Point<float>> swatches;
    int laidOutFor = -1, height = 0;
};

class GraphView final : public Block
{
public:
    explicit GraphView (Graph, int plotHeight = 170, std::optional<juce::Range<double>> atLeast = {});

    int heightFor (int width) override       { return title.heightFor (width) + plotHeight + 30; }
    void setCurrentPosition (double percent); // where the setting is now
    void setGraph (Graph);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    float xFor (double) const;
    float yFor (double) const;
    juce::String nameOfX (size_t index) const;
    void showValues();
    void findScale();

    Graph graph;
    const int plotHeight;
    const std::optional<juce::Range<double>> atLeast;
    RichText title;
    juce::Rectangle<float> plot;
    double low = 0, high = 1, step = 1, now = -1;
    int hovered = -1;
};

// A reading as a large number on a fine scale
class ScaleView final : public Block
{
public:
    ScaleView();
    void setReading (const NowReading&, bool small); // small = there are many
    int heightFor (int) override             { return small ? 41 : 52; }
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    NowReading reading;
    bool small = false;
    RichText label;
};

// A setting's name with its value on the right
class NameView final : public Block
{
public:
    NameView (juce::String n, juce::String v) : name (std::move (n)), value (std::move (v)) {}
    void setValue (const juce::String& v)    { if (std::exchange (value, v) != v) repaint(); }
    int heightFor (int) override             { return 54; }
    void paint (juce::Graphics&) override;

private:
    juce::String name, value;
};

// Two settings together: what was expected and what was measured
class CompareView final : public Block
{
public:
    CompareView (double e, double t, juce::String es, juce::String ts) : expected (e), together (t), expectedText (std::move (es)), togetherText (std::move (ts)) {}
    int heightFor (int) override             { return 46; }
    void paint (juce::Graphics&) override;

private:
    double expected, together;
    juce::String expectedText, togetherText;
};

// Large numbers side by side
class NumbersView final : public Block
{
public:
    explicit NumbersView (std::vector<std::pair<juce::String, juce::String>> n) : numbers (std::move (n)) {}
    int heightFor (int) override             { return 92; }
    void paint (juce::Graphics&) override;

private:
    std::vector<std::pair<juce::String, juce::String>> numbers;
};

// A name on the left, what there is to say about it on the right
class FactView final : public Block
{
public:
    FactView (const juce::String& name, const juce::String& text);
    int heightFor (int width) override       { return text.heightFor (jmax (60, width - nameWidth)) + 14; }
    void paint (juce::Graphics&) override;
    void resized() override                  { text.setBounds (nameWidth, 9, jmax (60, getWidth() - nameWidth), jmax (1, getHeight() - 9)); }

private:
    static int jmax (int a, int b) { return juce::jmax (a, b); }
    static constexpr int nameWidth = 132;
    juce::String name;
    RichText text;
};

class RuleView final : public Block
{
public:
    int heightFor (int) override             { return 1; }
    void paint (juce::Graphics& g) override  { g.fillAll (Theme::line); }
};

// A column of blocks that scrolls
class Column final : public juce::Viewport
{
public:
    Column();
    void clear();
    template <typename T> T& add (T* b, int gapAfter = 4) { blocks.add (b); b->gapAfter = gapAfter; content.addAndMakeVisible (b); b->setBufferedToImage (true); return *b; } // kept as pictures, because the rings behind them move
    void stack();                            // call after adding blocks or changing them
    void resized() override                  { Viewport::resized(); stack(); }

private:
    juce::Component content;
    juce::OwnedArray<Block> blocks;
};
