// The scrolling list with one explanation per knob, and optionally the details, graphs and tiny changes.
#pragma once

#include "Jobs.h"
#include "TextBlocks.h"

class ExplanationView final : public juce::Viewport
{
public:
    struct Show
    {
        bool details = false, graphs = false, tiny = false;
        bool operator== (const Show&) const = default;
    };

    ExplanationView();

    // text = shown instead while there is no scan
    void setScan (const FinishedScan&, bool pluginWasUpdated);
    void setMessage (const juce::String&);
    void setShow (Show);
    void setCurrentValues (const std::vector<float>&);  // moves the "now" line in the graphs
    juce::String getPlainText() const;
    int getNumGraphs() const        { return (int) graphs.size(); }

    void resized() override;

private:
    void rebuild();
    void stack();
    RichText& addText (std::vector<RichText::Line>);

    juce::Component content;
    juce::OwnedArray<Block> blocks;
    std::vector<std::pair<int, GraphView*>> graphs;      // which knob each one belongs to
    std::vector<RichText*> texts;
    FinishedScan scan;
    juce::String message;
    bool updated = false;
    Show show;
    std::vector<float> values;
};
