// A complete scan of one effect. The effect only ever runs in separate hidden worker processes,
// so a crash or freeze loses one test, not the scan.
#pragma once

#include "Measure.h"
#include "SelfCheck.h"
#include <atomic>
#include <functional>

struct ScanPoint
{
    std::vector<float> values;             // where every knob was set
    Measurement m;
    bool ok = false;
};

struct KnobRun                             // one knob from its lowest to its highest position
{
    int knob = 0;
    std::vector<ScanPoint> points;         // same order as KnobInfo::positions
};

struct PairRun                             // two knobs at a few positions each
{
    int a = 0, b = 0;
    std::vector<int> positionsA, positionsB;   // indices into KnobInfo::positions
    std::vector<ScanPoint> points;             // A changes slowest
};

struct ScanFailure { std::vector<int> knobs; juce::String what; };

struct ScanResult
{
    juce::String target, name, date;
    std::vector<KnobInfo> knobs;
    std::vector<float> start;              // the plugin's own starting settings
    Measurement atStart;
    std::vector<Measurement> repeats;      // the same starting settings again and again
    Measurement variation;                 // how much each reading differs by itself
    std::vector<KnobRun> alone;            // first round: the other knobs at their starting positions

    // The setting where the main effect clearly works
    bool workingFound = false, workingCompresses = false, workingIsStart = false;
    std::vector<float> working;
    Measurement atWorking;
    std::vector<KnobRun> whileWorking;     // second round

    std::vector<PairRun> pairs;
    bool pairsDropped = false;             // too many pairs to keep: only the sentences about them are left
    juce::StringArray pairTexts, pairGlances;
    std::vector<ScanFailure> failures;
    std::vector<SelfCheckItem> selfCheck;  // the built-in effect with known answers
    juce::String selfCheckError;           // why it couldn't be measured
    juce::String fileStamp;                // size and date of the plugin file, to notice updates
    juce::StringArray differsFromLast;     // knobs that measured differently from the scan before this one
    bool comparedWithLast = false;
    double seconds = 0;
    int tests = 0;

    juce::var toVar (bool compact = false) const;
    static ScanResult fromVar (const juce::var&);
};

struct ScanProgress
{
    juce::String stage;
    int done = 0, total = 0;               // of this stage
    double part = 0;                       // of the whole scan, 0 to 1
    double secondsLeft = -1;               // an estimate, -1 = not known yet
};

struct ScanOptions
{
    juce::String target;                   // "code:Name" or a .vst3 path
    int workers = 0;                       // 0 = choose
    std::atomic<bool>* cancel = nullptr;
    std::function<void (const ScanProgress&)> progress = {};
};

// Returns an error, or an empty string. After a cancel the error is "Cancelled".
juce::String runScan (const ScanOptions&, ScanResult&);

// Size and date of a plugin's file (or of the newest file in its folder)
juce::String fileStampOf (const juce::String& target);

// Measures the user's own settings in one hidden copy of the effect, which stays open between uses.
// Use it from one background thread.
class SettingsMeter
{
public:
    explicit SettingsMeter (const ScanOptions&);
    ~SettingsMeter();
    // Returns an error, or an empty string. The state file may be missing.
    juce::String measure (const std::vector<float>& knobValues, const juce::File& state, Measurement&);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Call first thing in the program: if it was started as a scan worker this does the work and returns true.
bool runAsScanWorker (const juce::StringArray& arguments);
