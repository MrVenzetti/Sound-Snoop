// Turns a finished scan into simple sentences, using fixed rules. Nothing here knows about any particular plugin.
#pragma once

#include "Scan.h"
#include <optional>

// A figure for the left side of the app: something to set or to aim for in another plugin
struct NowReading
{
    juce::String label, unit, text;          // text = the value as it is shown
    double value = 0, low = 0, high = 1;     // the ends of its scale
    bool fromMiddle = false;                 // the scale starts at 0 in the middle
};

struct Finding
{
    juce::String kind;       // "volume", "compression", "tone", ...
    juce::String text;       // a full sentence
    juce::String effect;     // short name of the general effect, e.g. "a small EQ boost"
    double weight = 0;       // how noticeable, to put the main thing first
    bool tiny = false;       // probably too small to hear
    juce::String brief;      // a few words for the overview; empty = only worth mentioning in the details
    std::vector<NowReading> figures; // the figures in the text, the main one first; only for a comparison with the input
};

struct SettingExplanation
{
    int setting = 0;
    juce::String name, glance;               // the overview: one short line
    juce::String title;                      // name and range
    std::vector<Finding> findings;           // the main thing first, tiny ones last
    juce::String effects;                    // "gain + distortion"
    juce::StringArray notes;                 // doubts, how it was tested, problems
    juce::StringArray withinVariation;       // changes no bigger than the readings vary by themselves
    bool matters = false;                    // it changes the sound at all
};

struct Explanation
{
    juce::String name;
    juce::String focus;                      // the headline: what kind of plugin this is, from the whole scan
    std::vector<Finding> beforeTouching;     // what the plugin does at its starting settings
    std::vector<SettingExplanation> settings;
    juce::String startGlance;                // the overview line for the starting settings
    juce::StringArray togetherGlance;        // the most important interactions, a few words each
    juce::StringArray together;              // special things settings do together
    juce::StringArray skipped, notes;
    juce::StringArray skippedNames;
    juce::StringArray warnings;              // reasons not to trust the scan; always shown
    juce::String basis;                      // where the other settings were, in one line
    juce::String repeatability;              // compared with the scan before
    juce::String toGlance() const;           // the overview: what each control does at a glance
    juce::String toText() const;             // all details
};

Explanation explain (const ScanResult&);

// Replaces the measurements of all pairs by the sentences about them (for plugins with very many settings)
void dropPairs (ScanResult&, const Explanation&);

// Names of the settings that measured clearly differently in two scans of the same plugin
juce::StringArray compareScans (const ScanResult& before, const ScanResult& now);

// What the whole plugin does at some settings, compared with its input
std::vector<Finding> describeSettings (const Measurement&, const Measurement& variation);
juce::String glanceOf (const std::vector<Finding>&, int most = 2);

// What one round of tests of one setting shows
std::vector<Finding> describeSettingRun (const ScanResult&, const SettingRun&);

// The round of tests that the explanation of a setting is based on; may be null
const SettingRun* runFor (const ScanResult&, int setting);

// What one setting is doing at the position it has now, looked up in the scan
struct SettingNow
{
    juce::String glance;
    std::vector<Finding> findings;
    juce::StringArray cautions;
};
SettingNow describeOneSettingNow (const ScanResult&, const Explanation&, int setting, const std::vector<float>& currentValues);

// Lines to draw for one setting, matching its findings
struct Graph
{
    struct Line { juce::String name; std::vector<double> x, y; };   // y can be NaN = not measured
    juce::String title, unit;
    std::vector<Line> lines;
    bool overFrequency = false;              // x = Hz; otherwise x = setting position in %
    juce::StringArray positions;             // names of the positions of a switch
};
std::vector<Graph> graphsFor (const ScanResult&, const SettingExplanation&, bool withTiny);

// What changes between two or more measurements in a row (also used for the settings summary)
enum class Wording { journey, switched, comparedWithDry };
std::vector<Finding> describeChange (const std::vector<const Measurement*>& points, const std::vector<juce::String>& labels,
                                     const std::vector<float>& travel, Wording, const Measurement& variation);

// The left side of the app: the plugin as it is set now, in the figures needed to rebuild it with other plugins
struct PanelNow
{
    static constexpr size_t most = 8;        // more than this doesn't stay readable
    std::vector<NowReading> readings;        // only what changes; most noticeable first
    std::optional<Graph> response;           // only when the tone changes
    juce::String unchanged, unmeasured;      // which of the main things don't change, and which couldn't be judged
    bool levelFollowsTone = false;           // the level changes, but only through the tone, so it has no figure of its own
    juce::String left;                       // what changes too, but didn't fit
};
PanelNow panelNow (const Measurement&, const Measurement& variation);
