// One short, plain sentence for each result. Fixed rules only: every sentence follows from the kind of a finding,
// so nothing is guessed. The exact figures always stand right below it.
#pragma once

#include "../scan/Explain.h"

namespace Plain
{
juce::String now (const std::vector<Finding>&);          // "Right now it holds the sound at a set level."
juce::String setting (const ScanResult&, const SettingExplanation&);  // "Turns the sound up. It also adds distortion above 65%."
}
