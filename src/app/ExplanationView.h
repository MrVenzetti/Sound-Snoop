// The right side of the screen: what every knob does, what knobs do together, and how the scan was made.
#pragma once

#include "Jobs.h"
#include "TextBlocks.h"

class ExplanationView final : public juce::Component
{
public:
    struct Show
    {
        bool details = false, graphs = true, tiny = false;
        bool operator== (const Show&) const = default;
    };
    enum Tab { now, knobs, together, about };

    ExplanationView();
    ~ExplanationView() override;

    // text = shown instead while there is no scan
    void setScan (const FinishedScan&, bool pluginWasUpdated);
    void setMessage (const juce::String&);
    void setShow (Show);
    void setCurrentValues (const std::vector<float>&, const juce::StringArray& texts);  // moves the "now" line in the graphs
    void selectKnob (int knob);                          // the knob's number in the plugin
    void setTab (Tab);
    void setNowPanel (juce::Component*);                 // in a narrow window "now" becomes a tab here
    juce::String getPlainText() const;                   // everything that can be read here, on all tabs
    int getNumGraphs() const;

    void resized() override;

private:
    class Names;
    using Lines = std::vector<RichText::Line>;
    Lines warnings() const, knobLines (const KnobExplanation&) const, togetherLines() const;
    std::vector<std::pair<juce::String, juce::String>> facts() const;
    const KnobExplanation* selected() const;
    void rebuild (bool toTop);
    void rebuildSoon (bool toTop);

    std::array<SonarButton, 4> tabs { SonarButton ("Now", SonarButton::Role::tab), SonarButton ("Knobs", SonarButton::Role::tab),
                                      SonarButton ("Together", SonarButton::Role::tab), SonarButton ("This scan", SonarButton::Role::tab) };
    std::unique_ptr<Names> names;
    juce::Viewport namesView;
    Column column;
    juce::Component* nowPanel = nullptr;
    std::vector<GraphView*> graphs;                      // of the selected knob
    NameView* nameView = nullptr;
    FinishedScan scan;
    juce::String message;
    juce::StringArray texts;
    std::vector<float> values;
    bool updated = false;
    Show show;
    Tab tab = knobs;
    int knob = -1;
};
