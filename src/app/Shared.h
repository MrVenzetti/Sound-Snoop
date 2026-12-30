// Memory shared between the main app and one live plugin process.
// Everything is fixed-size and nobody ever waits on it, so a frozen plugin can't block the main app.
#pragma once

#include <juce_core/juce_core.h>
#include <atomic>

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN // the full header redefines words that JUCE uses
#endif
#include <windows.h>
#include <realtimeapiset.h>
#undef small

enum class Phase : int { starting, loading, running, failed };

struct SharedParam
{
    char name[64];
    char text[64];
    std::atomic<float> value;
};

struct SharedData
{
    static constexpr juce::uint32 magicNumber = 0x534e4f50;
    static constexpr int maxParams = 1024;

    juce::uint32 magic;

    // Written once by the main app before the process starts
    juce::uint32 parentProcessId;
    juce::uint64 parentWindow;   // 0 = the plugin gets its own separate window
    char pluginPath[1024];
    char statePath[1024];        // the plugin's settings are saved here every few seconds
    int restoreState;            // 1 = start from the saved settings

    // Main app -> live process
    std::atomic<int> playing, usePlugin, quit;
    std::atomic<float> volumeDb;
    std::atomic<juce::uint32> soundChange;
    char soundPath[1024];        // "recording:name", or "make:name" for a sound the app makes itself
    std::atomic<int> locked;     // 1 = the plugin can't be changed (a scan is running)
    std::atomic<juce::uint32> saveNow; // counts requests to save the settings at once
    std::atomic<juce::uint32> paramChange;
    std::atomic<int> paramIndex;
    std::atomic<float> paramValue;

    // Live process -> main app
    std::atomic<int> phase;
    char message[1024];
    char pluginName[128];
    std::atomic<juce::uint64> windowBeat;     // last time the plugin's window thread was alive
    std::atomic<juce::uint64> audioEntered;   // when the plugin started its current audio block, 0 = not inside
    std::atomic<juce::uint64> audioBlocks, lateBlocks, savedStates;
    std::atomic<float> outputPeak, busiest;   // busiest = slowest block as a share of the time available
    std::atomic<int> editorWidth, editorHeight; // real screen pixels
    std::atomic<int> numParams, lastMoved;
    std::atomic<juce::uint32> moves;          // counts every change of the settings
    std::atomic<juce::uint32> saveDone;       // the last saveNow request that has been carried out
    std::atomic<float> matchDb;               // how much the sound without the plugin is turned up or down
    std::atomic<float> heardDb;               // loudness of what is really playing, over one loop
    std::atomic<juce::uint32> textVersion;    // odd while texts are being written
    SharedParam params[maxParams];
};

// Milliseconds that don't count time the PC spent asleep
inline juce::uint64 nowMs()
{
    ULONGLONG t = 0;
    QueryUnbiasedInterruptTime (&t);
    return t / 10000;
}

template <size_t size>
void copyText (char (&dest)[size], const juce::String& text) { text.copyToUTF8 (dest, size); }

class SharedMemory
{
public:
    SharedMemory (const juce::String& name, bool create)
    {
        if (create)
            handle = CreateFileMappingW (INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof (SharedData), name.toWideCharPointer());
        else
            handle = OpenFileMappingW (FILE_MAP_ALL_ACCESS, FALSE, name.toWideCharPointer());

        if (handle != nullptr)
            data = static_cast<SharedData*> (MapViewOfFile (handle, FILE_MAP_ALL_ACCESS, 0, 0, sizeof (SharedData)));

        if (create && data != nullptr)
        {
            std::memset ((void*) data, 0, sizeof (SharedData));
            data->magic = SharedData::magicNumber;
            data->lastMoved = -1;
        }
        else if (data != nullptr && data->magic != SharedData::magicNumber)
        {
            UnmapViewOfFile (data);
            data = nullptr;
        }
    }

    ~SharedMemory()
    {
        if (data != nullptr)   UnmapViewOfFile (data);
        if (handle != nullptr) CloseHandle (handle);
    }

    SharedData* operator->() const { return data; }
    SharedData* get() const        { return data; }

private:
    HANDLE handle = nullptr;
    SharedData* data = nullptr;

    JUCE_DECLARE_NON_COPYABLE (SharedMemory)
};
