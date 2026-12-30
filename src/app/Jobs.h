// Work that happens behind the main window's back: scans, loading saved scans, and measuring the current settings.
#pragma once

#include "../scan/Explain.h"
#include <mutex>
#include <optional>
#include <thread>

struct FinishedScan
{
    juce::String pluginPath, error;                     // error = nothing usable, and why ("Cancelled" after a cancel)
    juce::String note;                                  // for example: it couldn't be saved
    std::shared_ptr<const ScanResult> result;
    std::shared_ptr<const Explanation> explanation;
    bool wasScan = false;                               // false = loaded from disk
};

class ScanJob
{
public:
    ~ScanJob() { cancel(); finishThread(); }

    void scan (const juce::String& pluginPath, const juce::File& saveTo);
    void load (const juce::String& pluginPath, const juce::File&);
    void cancel()                { cancelled = true; }

    bool isScanning() const      { return scanning; }
    bool isLoading() const       { return loading; }
    ScanProgress getProgress();
    std::optional<FinishedScan> takeFinished();         // call regularly

private:
    void finishThread()          { if (thread.joinable()) thread.join(); }
    void deliver (FinishedScan);

    std::thread thread;
    std::atomic<bool> cancelled { false }, scanning { false }, loading { false };
    std::mutex mutex;
    ScanProgress progress;
    std::optional<FinishedScan> finished;
};

// Keeps one hidden copy of the plugin ready and measures the newest settings it is given
class SettingsSummary
{
public:
    struct Answer { juce::uint32 id = 0; juce::String error; Measurement m; };

    SettingsSummary (const juce::String& pluginPath);
    ~SettingsSummary();

    void measure (juce::uint32 id, std::vector<float> values, juce::File state);
    std::optional<Answer> takeAnswer();

private:
    void run();

    ScanOptions options;
    std::atomic<bool> stop { false };
    std::mutex mutex;
    std::condition_variable wake;
    struct Request { juce::uint32 id; std::vector<float> values; juce::File state; };
    std::optional<Request> request;
    std::optional<Answer> answer;
    std::thread thread;
};
