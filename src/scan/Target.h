// The thing being scanned: a VST3 plugin, or a simple effect written in code.
#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <memory>
#include <vector>

struct SettingInfo
{
    juce::String name, label;
    float start = 0.0f;                    // the plugin's real starting position
    juce::String skip;                     // not empty = don't test, and this is why
    juce::String doubt;                    // something the user should know about this control
    bool isSwitch = false;
    std::vector<float> positions;          // every position to test, from low to high
    std::vector<juce::String> texts;       // what the plugin shows at each position
    juce::String startText;

    juce::var toVar() const;
    static SettingInfo fromVar (const juce::var&);
};

class Target
{
public:
    static constexpr double rate = 48000.0;
    static constexpr int block = 512;

    virtual ~Target() = default;
    virtual juce::String getName() const = 0;
    virtual const std::vector<SettingInfo>& getSettings() const = 0;
    virtual int getLatency() const = 0;

    virtual void restoreState (const juce::MemoryBlock&) {}        // the plugin's own saved settings
    virtual void begin (const std::vector<float>& settingValues) = 0; // full reset, then these settings
    virtual void clearMemory() = 0;                                // between two tests at the same settings
    virtual void process (juce::AudioBuffer<float>& stereo) = 0;   // any length

    // "code:Name" or the path of a .vst3. Returns nullptr and an error if it can't be opened.
    static std::unique_ptr<Target> open (const juce::String& what, juce::String& error);
};
