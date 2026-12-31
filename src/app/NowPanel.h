// The left side of the screen: what the whole plugin is doing at its current settings, and the setting changed last.
#pragma once

#include "TextBlocks.h"

class NowPanel final : public juce::Component
{
public:
    using Lines = std::vector<RichText::Line>;
    struct State
    {
        juce::String headline, message;              // message = shown instead of the readings
        juce::String glance, note;
        std::vector<NowReading> readings;
        Lines checks;                                // what doesn't change, and what couldn't be measured
        std::optional<Graph> graph;
        Lines turned, more;                          // the setting changed last; what Details and Tiny changes add
    };

    NowPanel();
    void set (const State&);
    void setStatus (const juce::StringArray& parts); // name, output, last moved ...
    juce::String getMeaningAt (juce::Point<float> p) const  { return glance.getMeaningAt (p); }
    void resized() override                                 { column.setBounds (getLocalBounds()); }

private:
    std::array<ScaleView*, PanelNow::most> addScales();

    Column column;
    RichText &status, &headline, &message, &glance, &note;
    std::array<ScaleView*, PanelNow::most> scales;
    RichText &checks, &turned;
    GraphView* graph = nullptr;
    RichText* more = nullptr;
};

// The fine rings around the plugin. They travel outwards while it sounds, and a beam goes round during a scan.
class Rings final : public juce::Component
{
public:
    Rings();
    void setCentre (juce::Point<float> c)    { if (std::exchange (centre, c) != c) { background = {}; repaint(); } }
    void setLevel (float outputPeak);
    void setScanning (bool s)                { if (std::exchange (scanning, s) != s) repaint(); }
    void paint (juce::Graphics&) override;
    void resized() override                  { background = {}; }

private:
    void drawBackground (juce::Graphics&) const;
    void frame (double seconds);

    struct Ring { float radius, strength; };
    juce::Image background;                          // everything that doesn't move
    float backgroundScale = 0;
    std::vector<Ring> rings;
    juce::Point<float> centre;
    float level = 0;                                 // 0 = silent, 1 = full
    double last = 0, lastRing = 0, angle = 0;
    bool scanning = false;
    const bool still;                                // Windows is set to show no animations
    juce::VBlankAttachment vblank;
};
