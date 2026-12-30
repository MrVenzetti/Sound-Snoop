// The scanner's own check: a built-in effect whose exact behaviour is known, measured at the start of every scan.
#pragma once

#include "Measure.h"

struct SelfCheckItem
{
    juce::String what, unit;               // "gain", "dB"
    double expected = 0, measured = 0, allowed = 0;
    bool ok = false;

    juce::var toVar() const;
    static SelfCheckItem fromVar (const juce::var&);
};

namespace SelfCheck
{
constexpr const char* target = "code:SelfCheck";
int numModes();                            // the effect has one switch; each position does one known thing
// modes[i] = what was measured at position i
std::vector<SelfCheckItem> judge (const std::vector<Measurement>& modes);
}
