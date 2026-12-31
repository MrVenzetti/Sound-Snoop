// The headline: what kind of plugin this is. Judged from measured sound only, never from its name or maker.
#pragma once

#include "Explain.h"

// From the whole scan, so it doesn't change when settings are turned
juce::String focusOf (const ScanResult&, const Explanation&);

// Before a scan: a guess from the current settings alone
juce::String focusSoFar (const Measurement&, const Measurement& variation);
