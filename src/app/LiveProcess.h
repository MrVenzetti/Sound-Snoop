// The live plugin process: loads the plugin, plays the sound through it and shows its window.
#pragma once

#include "PluginLoader.h"
#include "Shared.h"
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>

// Loudness as heard (deep lows count less, highs a little more), averaged over up to one loop
class LoudnessMeter
{
public:
    void prepare (double rate);
    void clear()                                        { count = at = 0; sum = 0; samples = 0; }
    bool add (float left, float right);                  // true when a slice of 0.1 s is complete
    double average (int slices) const;                  // of the last slices of 0.1 s; 0 = nothing yet

private:
    juce::SingleThreadedIIRFilter filters[2][2];
    std::array<double, 150> slice {};
    int count = 0, at = 0, samples = 0, perSlice = 4800;
    double sum = 0;
};

class LiveEngine final : public juce::AudioIODeviceCallback
{
public:
    LiveEngine (LoadedPlugin& p, SharedData& s) : plugin (p), shared (s) {}

    void chooseSound (const juce::String& id);
    void settingsChanged() { ++changes; }   // the loudness must be compared afresh

    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}
    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int,
                                           const juce::AudioIODeviceCallbackContext&) override;

private:
    LoadedPlugin& plugin;
    SharedData& shared;
    juce::String soundId;
    juce::AudioBuffer<float> sound, work;
    juce::SpinLock soundLock;
    juce::MidiBuffer midi;
    juce::SmoothedValue<float> volume, playFade, pluginFade;
    juce::SmoothedValue<float> dryGain;                  // makes the sound without the plugin equally loud
    LoudnessMeter dryLoudness, wetLoudness, heardLoudness;
    std::atomic<int> changes { 0 };
    int changesSeen = 0, slicesSinceChange = 0;
    std::atomic<int> loopSlices { 30 };
    juce::AudioBuffer<float> late;                       // holds the dry sound back as long as the plugin does
    int lateAt = 0;
    float limiterGain = 1.0f;
    double rate = 0;
    int position = 0;
};

class LiveProcess final : private juce::Timer
{
public:
    explicit LiveProcess (const juce::String& memoryName);
    ~LiveProcess() override;

private:
    class EditorHolder;

    void start();
    void timerCallback() override;
    void fail (const juce::String&);
    void openWindow();
    void publishParams (bool texts);
    void saveState();
    void setLocked (bool);

    SharedMemory shared;
    HANDLE parentProcess = nullptr;
    LoadedPlugin plugin;
    std::unique_ptr<LiveEngine> engine;
    juce::AudioDeviceManager devices;
    std::unique_ptr<EditorHolder> holder;
    juce::MemoryBlock lastSaved;
    std::vector<float> lastValues;
    std::vector<int> streaks;                            // how long each setting has been moving without a pause
    std::vector<int> putBack;                            // how often each setting was put back while locked
    std::vector<HWND> disabledWindows;
    bool isLocked = false;
    juce::uint32 saveSeen = 0, movesAtSave = 0;
    int unexplainedSaves = 0;
    juce::uint32 soundSeen = 0, paramSeen = 0;
    int ticks = 0;
};
