// The pieces the explanations are made of: text whose technical terms explain themselves under the mouse, and graphs.
#pragma once

#include "../scan/Explain.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace Theme
{
const juce::Colour page { 0xff0f0f0f }, surface { 0xff191919 }, ink { 0xffefefef }, softInk { 0xff9c9c9c }, grid { 0xff303030 }, axis { 0xff474747 }, warning { 0xfffbb315 };
const std::array<juce::Colour, 3> series { juce::Colour (0xff338ced), juce::Colour (0xffe76624), juce::Colour (0xff00a888) };
}

// Anything that can be stacked in a column
class Block : public juce::Component
{
public:
    virtual int heightFor (int width) = 0;
};

class RichText final : public Block, public juce::TooltipClient
{
public:
    enum class Style { heading, body, bullet, small, warning };
    struct Line
    {
        juce::String text;
        Style style = Style::body;
        juce::String lead = {};              // bold start of the line, such as a knob's name; no hover meanings
        juce::Colour swatch = {};            // a colour key in front, for graphs
    };

    void setLines (std::vector<Line>);
    juce::String getPlainText() const;

    int heightFor (int width) override;
    void paint (juce::Graphics&) override;
    void resized() override                  { layOut (getWidth()); }
    juce::String getTooltip() override       { return getMeaningAt (getMouseXYRelative().toFloat()); }
    juce::String getMeaningAt (juce::Point<float>) const;

private:
    struct Run { juce::String text; float x = 0, y = 0, w = 0; int term = -1, line = 0; bool lead = false, underline = false; };
    void layOut (int width);
    static juce::Font fontFor (Style, bool lead);

    std::vector<Line> lines;
    std::vector<Run> runs;
    std::vector<std::pair<int, int>> spans;  // top and bottom of each line
    int laidOutFor = -1, height = 0;
};

class GraphView final : public Block
{
public:
    explicit GraphView (Graph);

    int heightFor (int width) override       { return title.heightFor (width - 16) + plotHeight + 24; }
    void setCurrentPosition (double percent); // where the knob is now
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    static constexpr int plotHeight = 118;
    float xFor (double) const;
    float yFor (double) const;
    juce::String nameOfX (size_t index) const;
    void showValues();

    Graph graph;
    RichText title;
    juce::Rectangle<float> plot;
    double low = 0, high = 1, step = 1, now = -1;
    int hovered = -1;
};
