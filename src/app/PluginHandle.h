// The main app's side of one live plugin process. A separate watcher thread notices crashes and freezes,
// shows the freeze warning and force-closes the process, because the main window may be stuck too.
#pragma once

#include "Shared.h"
#include <juce_events/juce_events.h>
#include <thread>

class PluginHandle
{
public:
    enum class Status { running, notResponding, crashed, closedAfterFreeze, failed, ended };

    // The process is gone, or never got going
    static bool hasStopped (Status s)  { return s == Status::crashed || s == Status::closedAfterFreeze || s == Status::failed; }

    struct Options
    {
        juce::String pluginPath, soundPath;
        juce::File stateFile;
        bool restoreState = false, playing = false, usePlugin = true, locked = false;
        float volumeDb = -18.0f;
        HWND container = nullptr; // where the plugin's window goes; null = its own separate window
        HWND mainWindow = nullptr;
    };

    explicit PluginHandle (const Options&);

    // Asks the process to close and force-closes it if it hasn't after waitMs. Handles messages while waiting.
    ~PluginHandle();

    Status getStatus() const       { return status; }
    juce::String getError() const  { return juce::String::fromUTF8 (shared->message); }
    SharedData& data() const       { return *shared.get(); }
    juce::uint32 getProcessId() const { return processId; }
    juce::uint64 getExitCode() const  { return exitCode; }
    juce::uint64 getUptimeMs() const  { return nowMs() - startedAt; }

    static constexpr int warnAfterMs = 4000, loadWarnAfterMs = 60000, closeAfterMs = 30000;

private:
    void watch();
    juce::uint64 stuckForMs() const;

    SharedMemory shared;
    HANDLE process = nullptr, job = nullptr, stopEvent = nullptr;
    HWND mainWindow = nullptr;
    juce::uint32 processId = 0;
    std::atomic<juce::uint64> exitCode { 0 };
    juce::uint64 startedAt = 0;
    std::atomic<Status> status { Status::running };
    std::thread watcher;

    JUCE_DECLARE_NON_COPYABLE (PluginHandle)
};
