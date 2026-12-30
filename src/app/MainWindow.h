// The main window: controls, the plugin's window on the left, the explanations on the right.
#pragma once

#include "ExplanationView.h"
#include "PluginHandle.h"
#include "SoundLibrary.h"
#include <juce_gui_extra/juce_gui_extra.h>

class MainComponent final : public juce::Component, private juce::Timer
{
public:
    struct Options
    {
        juce::String plugin;   // open this plugin at once
        juce::File log;        // write what's happening to this file, for automatic tests
        juce::File commands;   // read test commands from this file
        bool separateWindow = false;
    };

    explicit MainComponent (Options);
    ~MainComponent() override;

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    void timerCallback() override;
    void openPlugin (const juce::String& path, bool restore);
    void closePlugin();
    void showMessage (const juce::String& title, const juce::String& text, bool canReload);
    void findPlugins();
    void browse();
    void updatePlugin();
    void updateSize();
    void updateScan();
    void updateSummary();
    void updateNow();
    void pressScan();
    void setLocked (bool);
    void showCredits();
    void writeLog();
    void runTestCommands();
    bool isPluginReady() const;
    std::vector<float> getValues() const;
    juce::File getUserFile (const juce::String& pluginPath, const juce::String& folder, const juce::String& ending) const;
    juce::File getStateFile (const juce::String& path) const  { return getUserFile (path, {}, ".pluginstate"); }
    juce::File getScanFile (const juce::String& path) const   { return getUserFile (path, "scans", ".scan"); }

    Options options;
    std::unique_ptr<PluginHandle> plugin;
    std::unique_ptr<juce::HWNDComponent> container;
    PluginHandle::Status shownStatus = PluginHandle::Status::ended;
    juce::String currentPath;
    juce::StringArray pluginPaths;
    std::vector<LibrarySound> sounds;
    juce::uint32 textVersion = 0;
    bool closedSoonAfterReload = false, lastWasReload = false;
    juce::Point<int> pluginSize { 360, 480 }, seenPixels;

    // The scan
    ScanJob job;
    FinishedScan scan;
    bool wasScanning = false;

    // The summary of the current settings: measured again when the knobs have been still for a moment
    std::unique_ptr<SettingsSummary> summary;
    enum class SummaryStep { nothing, waiting, saving, measuring } step = SummaryStep::nothing;
    juce::uint32 movesSeen = 0, summaryId = 0, saveWanted = 0;
    juce::uint64 lastMoveAt = 0;
    std::optional<Measurement> measured;
    juce::String summaryError;
    int summariesDone = 0;

    juce::ComboBox pluginBox, soundBox;
    juce::TextButton browseButton { "Find..." }, playButton { "Play" }, throughButton { "With plugin" }, scanButton { "Scan" }, creditsButton { "Credits" };
    juce::Label volumeLabel { {}, "Volume" }, statusLabel;
    juce::Slider volumeSlider;
    juce::Label messageTitle, messageText;
    juce::TextButton reloadButton { "Reload plugin" }, freshButton { "Reload with start settings" };

    double progressValue = 0;
    juce::ProgressBar progressBar { progressValue };
    juce::Label progressLabel;
    juce::TextButton cancelButton { "Cancel" };
    RichText nowText;
    juce::Viewport nowView;
    juce::TextButton detailsButton { "Details" }, graphsButton { "Graphs" }, tinyButton { "Tiny changes" };
    ExplanationView explanations;
    juce::TooltipWindow tooltips { nullptr, 300 };

    std::unique_ptr<juce::FileChooser> chooser;
    int ticks = 0;
    juce::String lastCommand;
    juce::Point<float> tipPosition;
};

class MainWindow final : public juce::DocumentWindow
{
public:
    explicit MainWindow (MainComponent::Options);
    void closeButtonPressed() override;
};
