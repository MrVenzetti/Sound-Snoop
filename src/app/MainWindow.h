// The main window: the plugin's window in the middle with the controls around it, what it does now on the left, its settings on the right.
#pragma once

#include "ExplanationView.h"
#include "NowPanel.h"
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
    void paintOverChildren (juce::Graphics&) override;

private:
    void timerCallback() override;
    void openPlugin (const juce::String& path, bool restore);
    void closePlugin();
    void showMessage (const juce::String& heading, const juce::String& text, bool canReload);
    void findPlugins();
    void browse();
    void updatePlugin();
    void updateSize();
    void updateScan();
    void updateSummary();
    void updateNow();
    int centreWidth() const;
    int neededWidth (bool allColumns) const;
    int neededHeight() const;
    bool controlsInOneRow() const;
    void pressScan();
    void setLocked (bool);
    void showCredits();
    void writeLog();
    void runTestCommands();
    bool isPluginReady() const;
    std::vector<float> getValues() const;
    juce::StringArray getTexts() const;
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

    // The summary of the current settings: measured again when the settings have been still for a moment
    std::unique_ptr<SettingsSummary> summary;
    enum class SummaryStep { nothing, waiting, saving, measuring } step = SummaryStep::nothing;
    juce::uint32 movesSeen = 0, summaryId = 0, saveWanted = 0;
    juce::uint64 lastMoveAt = 0;
    std::optional<Measurement> measured;
    juce::String summaryError;
    int summariesDone = 0;

    Rings rings;
    juce::ComboBox pluginBox, soundBox;
    using Role = SonarButton::Role;
    SonarButton browseButton { "Find..." }, playButton { "Play" }, throughButton { "With plugin" }, scanButton { "Scan", Role::hot }, creditsButton { "Credits", Role::link };
    juce::Label volumeLabel { {}, "Volume" };
    juce::Slider volumeSlider;
    juce::Label messageTitle, messageText;
    SonarButton reloadButton { "Reload plugin" }, freshButton { "Reload with start settings" };

    double progressValue = 0;
    juce::ProgressBar progressBar { progressValue };
    juce::Label progressLabel;
    SonarButton cancelButton { "Cancel" };
    struct Card final : juce::Component
    {
        void paint (juce::Graphics& g) override
        {
            const auto area = getLocalBounds().toFloat().reduced (0.5f);
            g.setColour (Theme::surface);
            g.fillRoundedRectangle (area, 10.0f);
            g.setColour (Theme::accent.withAlpha (0.25f));
            g.drawRoundedRectangle (area, 10.0f, 1.0f);
        }
    } progressCard;
    juce::Rectangle<int> holeArea;
    TitleView title;
    NowPanel nowPanel;
    juce::String nowPlainText;                       // everything the left side says, for the automatic tests
    SonarButton detailsButton { "Details", Role::option }, graphsButton { "Graphs", Role::option }, tinyButton { "Tiny changes", Role::option };
    ExplanationView explanations;
    juce::uint32 movedMoves = 0;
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
