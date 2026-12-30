// The built-in sounds: recordings built into the program, and sounds the app makes itself.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>

struct LibrarySound
{
    juce::String id;        // "recording:name", or "make:name"
    juce::String label;     // "Drums: good for hearing compression"
    juce::String credit;    // empty for sounds made by the app
};

namespace SoundLibrary
{
std::vector<LibrarySound> all();
juce::AudioBuffer<float> load (const juce::String& id, double rate);  // stereo, loops without a click
juce::String credits();
}
