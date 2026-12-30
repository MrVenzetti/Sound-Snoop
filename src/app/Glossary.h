// Short plain meanings for every technical term the app can show. General meanings only, never measured numbers.
#pragma once

#include <juce_core/juce_core.h>

namespace Glossary
{
struct Match { int start = 0, length = 0, term = 0; };

// All terms in a text, longest first where they overlap, in reading order
std::vector<Match> find (const juce::String& text);
juce::String meaning (int term);
}
