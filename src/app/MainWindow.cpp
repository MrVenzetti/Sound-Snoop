#include "MainWindow.h"
#include "../scan/Focus.h"

using namespace juce;

namespace
{
constexpr int pickHeight = 44, buttonHeight = 40, rowGap = 14, footHeight = 34, leastCentre = 436, sidesTogether = 760, leastSides = 640, leastSide = 380;
int edgeFor (int width) { return width < 1250 ? 22 : 34; }
int gapFor (int width)  { return width < 1250 ? 26 : 38; }

HWND createContainer()
{
    static const auto registered = []
    {
        WNDCLASSW c {};
        c.lpfnWndProc = DefWindowProcW;
        c.hInstance = GetModuleHandleW (nullptr);
        c.lpszClassName = L"SoundSnoopContainer";
        c.hbrBackground = (HBRUSH) GetStockObject (BLACK_BRUSH);
        return RegisterClassW (&c);
    }();
    ignoreUnused (registered);
    return CreateWindowExW (0, L"SoundSnoopContainer", L"", WS_POPUP | WS_CLIPCHILDREN | WS_CLIPSIBLINGS,
                            0, 0, 10, 10, nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
}

String timeText (double seconds)
{
    if (seconds < 60)   return "about " + String (jmax (1, roundToInt (seconds))) + " s left";
    if (seconds < 5400) return "about " + String (roundToInt (seconds / 60.0)) + " min left";
    return "about " + String (seconds / 3600.0, 1) + " hours left";
}

const char* const scanFirst = "Press Scan first. A hidden copy of the plugin then changes every setting by itself, and an explanation of each one appears here. Your own settings stay as they are.";
const char* const scanRuns = "The scan is running. The explanations appear here when it ends.";
} // namespace

//==============================================================================
MainComponent::MainComponent (Options o) : options (std::move (o))
{
    for (auto* c : std::initializer_list<Component*> { &rings, &title, &pluginBox, &browseButton, &soundBox, &playButton, &throughButton,
                                                       &volumeLabel, &volumeSlider, &scanButton, &creditsButton,
                                                       &nowPanel, &detailsButton, &graphsButton, &tinyButton, &explanations })
        addAndMakeVisible (c);
    for (auto* c : std::initializer_list<Component*> { &messageTitle, &messageText, &reloadButton, &freshButton, &progressCard, &progressBar, &progressLabel, &cancelButton })
        addChildComponent (c);

    for (auto* c : std::initializer_list<Component*> { &pluginBox, &soundBox, &volumeLabel, &volumeSlider, &messageTitle, &messageText, &progressCard, &progressLabel })
        c->setBufferedToImage (true); // the rings behind them move, but these don't

    findPlugins();
    pluginBox.setTextWhenNothingSelected ("Choose a plugin");
    pluginBox.onChange = [this]
    {
        const auto i = pluginBox.getSelectedId() - 1;
        if (isPositiveAndBelow (i, pluginPaths.size()))
            openPlugin (pluginPaths[i], false);
    };
    browseButton.onClick = [this] { browse(); };

    sounds = SoundLibrary::all();
    for (size_t i = 0; i < sounds.size(); ++i)
        soundBox.addItem (sounds[i].label, (int) i + 1);
    soundBox.setSelectedId (1, dontSendNotification);
    soundBox.onChange = [this]
    {
        if (plugin != nullptr)
        {
            copyText (plugin->data().soundPath, sounds[(size_t) soundBox.getSelectedItemIndex()].id);
            ++plugin->data().soundChange;
        }
    };

    playButton.setClickingTogglesState (true);
    playButton.onClick = [this]
    {
        playButton.setButtonText (playButton.getToggleState() ? "Stop" : "Play");
        if (plugin != nullptr)
            plugin->data().playing = playButton.getToggleState() ? 1 : 0;
    };
    throughButton.setClickingTogglesState (true);
    throughButton.setToggleState (true, dontSendNotification);
    throughButton.setTooltip ("Switches between the sound with and without the plugin. Only the sound without the plugin is adjusted, so that both are equally loud.");
    throughButton.onClick = [this]
    {
        throughButton.setButtonText (throughButton.getToggleState() ? "With plugin" : "Without plugin");
        if (plugin != nullptr)
            plugin->data().usePlugin = throughButton.getToggleState() ? 1 : 0;
    };
    volumeSlider.setSliderStyle (Slider::LinearHorizontal);
    volumeSlider.setTextBoxStyle (Slider::TextBoxRight, false, 48, 24);
    volumeSlider.setRange (-60.0, 0.0, 1.0);
    volumeSlider.setTextValueSuffix (" dB");
    volumeSlider.setValue (-18.0, dontSendNotification);
    volumeSlider.onValueChange = [this]
    {
        if (plugin != nullptr)
            plugin->data().volumeDb = (float) volumeSlider.getValue();
    };

    scanButton.onClick = [this] { pressScan(); };
    cancelButton.onClick = [this]
    {
        job.cancel();
        cancelButton.setEnabled (false);
        progressLabel.setText ("Cancelling...", dontSendNotification);
    };
    creditsButton.onClick = [this] { showCredits(); };
    for (auto* b : { &detailsButton, &graphsButton, &tinyButton })
    {
        b->setClickingTogglesState (true);
        b->onClick = [this]
        {
            explanations.setShow ({ detailsButton.getToggleState(), graphsButton.getToggleState(), tinyButton.getToggleState() });
            updateNow();
            resized();
        };
    }
    graphsButton.setToggleState (true, dontSendNotification);
    progressBar.setPercentageDisplay (false);

    volumeLabel.setFont (Type::font (14.0f));
    volumeLabel.setBorderSize ({ 0, 0, 0, 0 });
    progressLabel.setFont (Type::font (15.5f));
    progressLabel.setBorderSize ({ 0, 0, 0, 0 });
    messageTitle.setFont (Type::font (28.0f, Type::light, -0.02f));
    messageTitle.setJustificationType (Justification::topLeft);
    messageTitle.setMinimumHorizontalScale (0.8f);
    messageText.setFont (Type::font (15.5f));
    messageText.setJustificationType (Justification::topLeft);
    reloadButton.onClick = [this] { openPlugin (currentPath, true); };
    freshButton.onClick = [this] { openPlugin (currentPath, false); };

    showMessage ("Choose a plugin to start", "Pick one from the list at the top, or press Find.", false);
    explanations.setMessage (scanFirst);
    updateNow();
    Point<int> room (1600, 1000);
    if (auto* screen = Desktop::getInstance().getDisplays().getPrimaryDisplay()) room = { (int) screen->userBounds.getWidth() - 40, (int) screen->userBounds.getHeight() - 60 };
    setSize (jmax (neededWidth (false), jmin (room.x, 1380)), jmin (room.y, 790));
    startTimerHz (20);

    if (options.plugin.isNotEmpty())
        MessageManager::callAsync ([safe = SafePointer (this)] { if (safe != nullptr) safe->openPlugin (safe->options.plugin, false); });
}

MainComponent::~MainComponent()
{
    stopTimer();
    job.cancel();
    closePlugin();
}

void MainComponent::findPlugins()
{
    const File folder ("C:\\Program Files\\Common Files\\VST3");
    for (const auto& entry : RangedDirectoryIterator (folder, true, "*.vst3", File::findFilesAndDirectories))
        if (! entry.getFile().getFullPathName().dropLastCharacters (5).containsIgnoreCase (".vst3")) // skip files inside bundles
            pluginPaths.add (entry.getFile().getFullPathName());

    std::sort (pluginPaths.begin(), pluginPaths.end(), [] (const String& a, const String& b)
               { return File (a).getFileName().compareIgnoreCase (File (b).getFileName()) < 0; });
    for (int i = 0; i < pluginPaths.size(); ++i)
        pluginBox.addItem (File (pluginPaths[i]).getFileNameWithoutExtension(), i + 1);
}

void MainComponent::browse()
{
    chooser = std::make_unique<FileChooser> ("Choose a VST3 effect", File ("C:\\Program Files\\Common Files\\VST3"), "*.vst3");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles, [this] (const FileChooser& c)
    {
        if (c.getResult() != File())
        {
            pluginBox.setSelectedId (0, dontSendNotification);
            openPlugin (c.getResult().getFullPathName(), false);
        }
    });
}

File MainComponent::getUserFile (const String& path, const String& folder, const String& ending) const
{
    auto f = File::getSpecialLocation (File::currentExecutableFile).getSiblingFile ("Sound Snoop data");
    if (folder.isNotEmpty()) f = f.getChildFile (folder);
    return f.getChildFile (File (path).getFileNameWithoutExtension() + "_" + String::toHexString (path.toLowerCase().hashCode64()) + ending);
}

void MainComponent::closePlugin()
{
    if (container != nullptr)
        container->setVisible (false);
    summary.reset();
    step = SummaryStep::nothing;
    plugin.reset();    // first the process, then the window that held it
    container.reset();
}

void MainComponent::openPlugin (const String& path, bool restore)
{
    closePlugin();
    if (path != currentPath)
    {
        scan = {};
        explanations.setMessage (getScanFile (path).existsAsFile() ? String ("Opening the saved scan...") : String (scanFirst));
        if (! job.isScanning()) job.load (path, getScanFile (path));
    }
    measured.reset();
    summaryError.clear();
    currentPath = path;
    pluginBox.setText (File (path).getFileNameWithoutExtension(), dontSendNotification);
    lastWasReload = restore;
    textVersion = 0;
    seenPixels = {};
    movesSeen = 0;

    PluginHandle::Options o;
    o.pluginPath = path;
    o.stateFile = getStateFile (path);
    o.restoreState = restore && o.stateFile.existsAsFile();
    o.soundPath = sounds[(size_t) soundBox.getSelectedItemIndex()].id;
    o.locked = job.isScanning();
    o.playing = playButton.getToggleState();
    o.usePlugin = throughButton.getToggleState();
    o.volumeDb = (float) volumeSlider.getValue();
    if (auto* peer = getPeer())
        o.mainWindow = (HWND) peer->getNativeHandle();

    if (! options.separateWindow)
    {
        container = std::make_unique<HWNDComponent>();
        container->setHWND (createContainer());
        addChildComponent (*container);
        o.container = (HWND) container->getHWND();
    }

    resized();
    movedMoves = 0;
    plugin = std::make_unique<PluginHandle> (o);
    if (job.isScanning()) setLocked (true);
    shownStatus = PluginHandle::Status::running;
    showMessage ("Loading " + File (path).getFileNameWithoutExtension() + "...", "Some plugins take a while the first time.", false);
}

void MainComponent::showMessage (const String& heading, const String& text, bool canReload)
{
    const auto show = heading.isNotEmpty();
    messageTitle.setText (heading, dontSendNotification);
    messageText.setText (text, dontSendNotification);
    messageTitle.setVisible (show);
    messageText.setVisible (show);
    reloadButton.setVisible (canReload);
    freshButton.setVisible (canReload && closedSoonAfterReload);
    resized(); // the text decides where the buttons go
    updateNow();
    if (container != nullptr)
        container->setVisible (! show);
}

bool MainComponent::isPluginReady() const
{
    return plugin != nullptr && plugin->getStatus() == PluginHandle::Status::running && plugin->data().phase == (int) Phase::running;
}

void MainComponent::timerCallback()
{
    ++ticks;
    updatePlugin();
    updateScan();
    updateSummary();
    if (options.commands != File())
        runTestCommands();
    if (options.log != File() && ticks % 4 == 0)
        writeLog();
}

void MainComponent::updatePlugin()
{
    if (plugin != nullptr)
    {
        auto& d = plugin->data();
        const auto status = plugin->getStatus();
        const auto phase = (Phase) d.phase.load();
        const auto name = d.pluginName[0] != 0 ? String::fromUTF8 (d.pluginName) : File (currentPath).getFileNameWithoutExtension();

        if (status == PluginHandle::Status::running && phase == Phase::running)
        {
            updateSize();
            if (messageTitle.isVisible())
                showMessage ({}, {}, false);
        }
        else if (status == PluginHandle::Status::running && phase == Phase::failed && shownStatus != PluginHandle::Status::failed)
        {
            shownStatus = PluginHandle::Status::failed;
            showMessage (name + " couldn't be opened", plugin->getError(), false);
        }
        else if (status != shownStatus && PluginHandle::hasStopped (status))
        {
            shownStatus = status;
            const auto hasSaved = getStateFile (currentPath).existsAsFile();
            closedSoonAfterReload = lastWasReload && plugin->getUptimeMs() < 60000;
            const String after = hasSaved ? " This app is still fine. Press the button to open the plugin again with your latest saved settings."
                                          : " This app is still fine. Press the button to open the plugin again.";
            if (status == PluginHandle::Status::crashed)
                showMessage (name + " crashed", "The plugin stopped working and closed itself." + after, true);
            else if (status == PluginHandle::Status::closedAfterFreeze)
                showMessage (name + " froze and was closed", "The plugin stopped responding." + after, true);
            else
                showMessage (name + " couldn't be opened", plugin->getError(), false);
        }

        if (const auto version = d.textVersion.load(); version != textVersion && (version & 1) == 0 && isPluginReady())
        {
            textVersion = version;
            explanations.setCurrentValues (getValues(), getTexts());
            if (const auto i = d.lastMoved.load(); i >= 0 && d.moves != movedMoves) { movedMoves = d.moves; explanations.selectSetting (i); } // follow the setting being changed
            updateNow();
        }

        StringArray s { name };
        const auto sounding = status == PluginHandle::Status::running && phase == Phase::running;
        if (status == PluginHandle::Status::notResponding)
            s.add ("not responding");
        else if (sounding)
        {
            s.add ("output " + String (roundToInt (Decibels::gainToDecibels (d.outputPeak.load(), -100.0f))) + " dB");
            if (const auto i = d.lastMoved.load(); i >= 0)
                s.add ("last moved: " + String::fromUTF8 (d.params[i].name) + " = " + String::fromUTF8 (d.params[i].text));
            if (d.message[0] != 0)
                s.add (String::fromUTF8 (d.message));
        }
        if (job.isScanning())
            s.add ("locked until the scan ends");
        nowPanel.setStatus (s);
        rings.setLevel (sounding ? d.outputPeak.load() : 0.0f);
    }
}

//==============================================================================
std::vector<float> MainComponent::getValues() const
{
    std::vector<float> v;
    if (plugin != nullptr)
        for (int i = 0; i < plugin->data().numParams; ++i) v.push_back (plugin->data().params[i].value);
    return v;
}

StringArray MainComponent::getTexts() const
{
    StringArray t;
    if (plugin != nullptr)
        for (int i = 0; i < plugin->data().numParams; ++i) t.add (String::fromUTF8 (plugin->data().params[i].text));
    return t;
}

void MainComponent::pressScan()
{
    if (job.isScanning() || currentPath.isEmpty() || plugin == nullptr) return;
    setLocked (true);
    job.scan (currentPath, getScanFile (currentPath));
}

// Nobody can change the plugin during a scan
void MainComponent::setLocked (bool lock)
{
    if (plugin != nullptr) plugin->data().locked = lock ? 1 : 0;
    if (container != nullptr)
    {
        EnableWindow ((HWND) container->getHWND(), ! lock);
        if (auto* peer = getPeer(); lock && peer != nullptr) SetFocus ((HWND) peer->getNativeHandle()); // takes the keyboard away from it too
    }
}

void MainComponent::updateScan()
{
    const auto scanning = job.isScanning();
    if (scanning != wasScanning)
    {
        wasScanning = scanning;
        setLocked (scanning);
        for (auto* c : std::initializer_list<Component*> { &progressCard, &progressBar, &progressLabel, &cancelButton }) c->setVisible (scanning);
        if (scanning && scan.result == nullptr) explanations.setMessage (scanRuns);
        cancelButton.setEnabled (true);
        pluginBox.setEnabled (! scanning);
        browseButton.setEnabled (! scanning);
        rings.setScanning (scanning);
        updateNow();
        resized();
    }
    if (scanning)
    {
        const auto p = job.getProgress();
        progressValue = p.part;
        if (cancelButton.isEnabled())
            progressLabel.setText (p.stage + (p.total > 0 ? " (" + String (p.done) + " of " + String (p.total) + ")" : String()) + ", "
                                   + (p.secondsLeft >= 0 ? timeText (p.secondsLeft) : String ("estimating the time...")), dontSendNotification);
    }
    if (auto f = job.takeFinished())
    {
        if (f->pluginPath == currentPath)
        {
            if (f->result != nullptr)
            {
                scan = *f;
                explanations.setScan (scan, scan.result->fileStamp != fileStampOf (currentPath));
            }
            else if (scan.result == nullptr)
                explanations.setMessage (f->error == "Cancelled" ? "The scan was cancelled. " + String (scanFirst) : f->error);
            else if (f->error != "Cancelled")
            {
                scan.note = "The new scan didn't work, so this is the one before it. " + f->error;
                explanations.setScan (scan, scan.result->fileStamp != fileStampOf (currentPath));
            }
        }
        updateNow();
        resized();
    }
    scanButton.setEnabled (! scanning && ! job.isLoading() && plugin != nullptr && isPluginReady());
    if (const String text = scan.result != nullptr ? "Scan again" : "Scan"; scanButton.getButtonText() != text)
    {
        scanButton.setButtonText (text);
        resized();
    }
}

//==============================================================================
void MainComponent::updateSummary()
{
    if (! isPluginReady()) return;
    auto& d = plugin->data();
    const auto before = step;

    if (summary == nullptr)
    {
        summary = std::make_unique<SettingsSummary> (currentPath);
        step = SummaryStep::waiting;
        movesSeen = d.moves;
        lastMoveAt = nowMs();
    }
    if (const auto m = d.moves.load(); m != movesSeen)
    {
        movesSeen = m;
        lastMoveAt = nowMs();
        step = SummaryStep::waiting;
    }
    if (step == SummaryStep::waiting && nowMs() - lastMoveAt > 700 && ! job.isScanning())
    {
        saveWanted = ++d.saveNow;
        step = SummaryStep::saving;
    }
    if (step == SummaryStep::saving && d.saveDone == saveWanted && d.moves == movesSeen)
    {
        summary->measure (++summaryId, getValues(), getStateFile (currentPath));
        step = SummaryStep::measuring;
    }
    if (auto a = summary->takeAnswer(); a && a->id == summaryId && step == SummaryStep::measuring)
    {
        step = SummaryStep::nothing;
        ++summariesDone;
        summaryError = a->error;
        if (a->error.isEmpty()) measured = a->m; else measured.reset();
    }
    if (step != before) updateNow();
}

// The left side: the whole plugin at its current settings, and the setting changed last
void MainComponent::updateNow()
{
    using Style = RichText::Style;
    NowPanel::State s;
    std::vector<RichText::Line> log;
    const auto details = detailsButton.getToggleState(), tiny = tinyButton.getToggleState();
    const auto addFindings = [&] (std::vector<RichText::Line>& to, const std::vector<Finding>& findings)
    {
        for (auto& f : findings)
            if (f.tiny ? tiny : details) to.push_back ({ f.text, Style::bullet, f.tiny ? "Tiny:" : "" });
    };
    const auto dead = plugin != nullptr && PluginHandle::hasStopped (plugin->getStatus());

    if (dead)
    {
        s.headline = "No signal";
        s.message = plugin->getStatus() == PluginHandle::Status::failed ? "This plugin couldn't be opened." : "Reload the plugin to see its readings again.";
    }
    else if (summaryError.isNotEmpty())
    {
        s.headline = "Not measured";
        s.message = summaryError;
    }
    else if (measured)
    {
        const auto variation = scan.result != nullptr ? scan.result->variation : Measurement();
        const auto findings = describeSettings (*measured, variation);
        const auto g = glanceOf (findings, 3);
        s.headline = scan.explanation != nullptr ? scan.explanation->focus : focusSoFar (*measured, variation);
        s.glance = g.isNotEmpty() ? g : findings.empty() ? String ("No change to the sound found with these tests") : String ("Only tiny changes to the sound");
        const auto now = panelNow (*measured, variation);
        s.readings = now.readings;
        if (now.left.isNotEmpty())       s.checks.push_back ({ "Also changes: " + now.left, Style::small });
        if (now.levelFollowsTone)        s.checks.push_back ({ "Changes only through the EQ: level", Style::small });
        if (now.unchanged.isNotEmpty())  s.checks.push_back ({ "No change: " + now.unchanged, Style::small });
        if (now.unmeasured.isNotEmpty()) s.checks.push_back ({ "Couldn't measure: " + now.unmeasured, Style::small });
        if (graphsButton.getToggleState()) s.graph = now.response;
        addFindings (s.more, findings);
        if (step != SummaryStep::nothing)
            s.note = job.isScanning() ? "This is measured again after the scan." : "Measuring your new settings...";
    }
    else if (plugin == nullptr)
    {
        s.headline = "Nothing to listen to yet";
        s.message = "Choose a plugin first.";
    }
    else
    {
        s.headline = "Listening...";
        s.message = "Measuring...";
    }
    log.push_back ({ s.glance.isNotEmpty() ? s.glance : s.message, Style::body, "Whole plugin now" });
    log.push_back ({ s.headline });
    for (auto& r : s.readings) log.push_back ({ (r.label + " " + r.text + " " + r.unit).trimEnd() });
    log.insert (log.end(), s.checks.begin(), s.checks.end());
    log.insert (log.end(), s.more.begin(), s.more.end());
    if (s.note.isNotEmpty()) log.push_back ({ s.note });

    if (plugin != nullptr && ! dead)
    {
        const auto& d = plugin->data();
        if (const auto i = d.lastMoved.load(); i >= 0 && i < d.numParams)
        {
            const auto name = String::fromUTF8 (d.params[i].name), value = String::fromUTF8 (d.params[i].text);
            if (scan.result == nullptr)
                s.turned.push_back ({ "Press Scan first", Style::body, name + " = " + value });
            else
            {
                const auto now = describeOneSettingNow (*scan.result, *scan.explanation, i, getValues());
                s.turned.push_back ({ now.glance, Style::body, name + " = " + value });
                addFindings (s.turned, now.findings);
                for (auto& c : now.cautions) s.turned.push_back ({ c, Style::small });
            }
        }
        else
            s.turned.push_back ({ "Change a setting to see what it is doing at that position.", Style::small });
    }
    log.insert (log.end(), s.turned.begin(), s.turned.end());
    nowPlainText = RichText::toPlainText (log);
    nowPanel.set (s);
}

void MainComponent::showCredits()
{
    auto* text = new TextEditor();
    text->setMultiLine (true);
    text->setReadOnly (true);
    text->setCaretVisible (false);
    text->setScrollToShowCursor (false); // begin at the top
    text->setFont (Type::font (15.5f));
    text->setBorder ({ 14, 18, 14, 8 });
    text->setText (SoundLibrary::credits());
    text->setSize (560, 480);
    DialogWindow::LaunchOptions o;
    o.content.setOwned (text);
    o.dialogTitle = "Credits";
    o.dialogBackgroundColour = Theme::surface;
    o.componentToCentreAround = this;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}

void MainComponent::updateSize()
{
    auto* peer = getPeer();
    const Point<int> pixels { plugin->data().editorWidth, plugin->data().editorHeight };
    if (peer == nullptr || container == nullptr || pixels.x <= 0 || pixels.y <= 0)
        return;

    const auto scale = peer->getPlatformScaleFactor();
    const Point<int> size { roundToInt (std::ceil (pixels.x / scale)), roundToInt (std::ceil (pixels.y / scale)) };
    if (size == pluginSize && container->getWidth() == size.x && seenPixels == pixels)
        return;
    seenPixels = pixels;
    pluginSize = size;

    // Grow the window when the plugin needs more room; never shrink one the user has made bigger
    const auto screen = Desktop::getInstance().getDisplays().getDisplayForRect (getScreenBounds())->userBounds.toNearestInt();
    const auto w = jmax (getWidth(), neededWidth (false), jmin (neededWidth (true), screen.getWidth() - 40));
    const auto h = jmax (getHeight(), neededHeight());
    if (w != getWidth() || h != getHeight())
    {
        setSize (w, h);
        if (auto* window = getTopLevelComponent(); window != nullptr && window != this && ! screen.contains (window->getBounds())) // keep it on the screen
            window->setTopLeftPosition (jmax (screen.getX(), jmin (window->getX(), screen.getRight() - window->getWidth())),
                                        jmax (screen.getY() + 32, jmin (window->getY(), screen.getBottom() - window->getHeight())));
    }
    else
        resized();
}

int MainComponent::centreWidth() const       { return jmax (leastCentre, pluginSize.x); }
bool MainComponent::controlsInOneRow() const { return centreWidth() >= 800; }

int MainComponent::neededWidth (bool allColumns) const
{
    return allColumns ? centreWidth() + sidesTogether + 2 * 38 + 2 * 34 : centreWidth() + leastSide + 26 + 2 * 22;
}

int MainComponent::neededHeight() const
{
    return 20 + pickHeight + rowGap + pluginSize.y + rowGap + (controlsInOneRow() ? pickHeight : buttonHeight + 10 + pickHeight) + 18;
}

void MainComponent::paint (Graphics& g) { g.fillAll (Theme::page); }

// Drawn over the rings and under the controls' own windows
void MainComponent::paintOverChildren (Graphics& g)
{
    const auto hole = holeArea.toFloat();
    if (messageTitle.isVisible())
    {
        g.setColour (Theme::accent.withAlpha (0.4f));
        g.drawRect (hole.expanded (1.0f), 1.0f);
    }
}

void MainComponent::resized()
{
    rings.setBounds (getLocalBounds());
    const auto gap = gapFor (getWidth()), centre = centreWidth();
    auto area = getLocalBounds().reduced (edgeFor (getWidth()), 0).withTrimmedTop (20).withTrimmedBottom (18);

    // Three columns, or two in a narrow window: then the left one becomes a tab on the right
    const auto sides = area.getWidth() - centre - 2 * gap;
    const auto narrow = sides < leastSides;
    auto left = narrow ? juce::Rectangle<int>() : area.removeFromLeft (roundToInt (sides * 0.41));
    if (! narrow) area.removeFromLeft (gap);
    auto middle = area.removeFromLeft (centre);
    area.removeFromLeft (gap);
    auto right = area;

    title.setVisible (! narrow);
    if (narrow)
    {
        explanations.setNowPanel (&nowPanel);
    }
    else
    {
        if (nowPanel.getParentComponent() != this)
        {
            explanations.setNowPanel (nullptr);
            addAndMakeVisible (nowPanel);
        }
        title.setBounds (left.removeFromTop (pickHeight));
        left.removeFromTop (rowGap);
        nowPanel.setBounds (left);
    }

    // Middle: choosing, the plugin, listening
    auto row = middle.removeFromTop (pickHeight);
    scanButton.setBounds (row.removeFromRight (scanButton.idealWidth()));
    row.removeFromRight (8);
    browseButton.setBounds (row.removeFromRight (browseButton.idealWidth()));
    row.removeFromRight (8);
    pluginBox.setBounds (row);
    middle.removeFromTop (rowGap);
    holeArea = middle.removeFromTop (pluginSize.y).withSizeKeepingCentre (pluginSize.x, pluginSize.y);
    if (container != nullptr) container->setBounds (holeArea);
    rings.setCentre (holeArea.toFloat().getCentre());

    middle.removeFromTop (rowGap);
    const auto one = controlsInOneRow();
    row = middle.removeFromTop (one ? pickHeight : buttonHeight);
    const auto fit = [&] (juce::Rectangle<int> r) { return r.withSizeKeepingCentre (r.getWidth(), buttonHeight); };
    playButton.setBounds (fit (row.removeFromLeft (66)));
    row.removeFromLeft (8);
    throughButton.setBounds (fit (row.removeFromLeft (130)));
    auto volume = row.removeFromRight (one ? 250 : jmin (250, row.getWidth() - 14));
    volumeLabel.setBounds (fit (volume.removeFromLeft (54)));
    volumeSlider.setBounds (fit (volume));
    if (one)
        soundBox.setBounds (row.reduced (16, 0));
    else
    {
        middle.removeFromTop (10);
        soundBox.setBounds (middle.removeFromTop (pickHeight));
    }

    auto message = holeArea.reduced (22, 20);
    const auto titleHeight = jlimit (36, 110, (int) std::ceil (Type::width (messageTitle.getFont(), messageTitle.getText()) / (float) jmax (1, message.getWidth() - 12)) * 36 + 6);
    messageTitle.setBounds (message.removeFromTop (titleHeight));
    AttributedString words;
    words.append (messageText.getText(), messageText.getFont());
    TextLayout layout;
    layout.createLayout (words, (float) jmax (40, message.getWidth() - 12));
    messageText.setBounds (message.removeFromTop (jmin (jmax (40, message.getHeight() - 90), (int) std::ceil (layout.getHeight()) + 14)));
    message.removeFromLeft (5); // in line with the text
    message.removeFromTop (8);
    reloadButton.setBounds (message.removeFromTop (buttonHeight).withWidth (reloadButton.idealWidth()));
    message.removeFromTop (8);
    freshButton.setBounds (message.removeFromTop (buttonHeight).withWidth (freshButton.idealWidth()));

    // Right: the explanations, with what to show in them at the bottom
    auto foot = right.removeFromBottom (footHeight);
    for (auto* b : { &detailsButton, &graphsButton, &tinyButton })
    {
        b->setBounds (foot.removeFromLeft (b->idealWidth() + 1));
        foot.removeFromLeft (22);
    }
    creditsButton.setBounds (foot.removeFromRight (creditsButton.idealWidth() + 1));
    right.removeFromBottom (10);
    if (progressBar.isVisible())
    {
        auto card = right.removeFromBottom (74);
        right.removeFromBottom (12);
        progressCard.setBounds (card);
        card.reduce (14, 9);
        auto line = card.removeFromTop (36);
        cancelButton.setBounds (line.removeFromRight (cancelButton.idealWidth()));
        line.removeFromRight (10);
        progressLabel.setBounds (line);
        progressBar.setBounds (card.removeFromBottom (12));
    }
    explanations.setBounds (right);
    repaint();
}

//==============================================================================
// Automatic tests: the app writes one line describing itself, and obeys simple commands from a file.
void MainComponent::writeLog()
{
    auto* o = new DynamicObject();
    const var line (o);
    o->setProperty ("tick", ticks);
    o->setProperty ("message", messageTitle.isVisible() ? messageTitle.getText() : String());
    o->setProperty ("reloadShown", reloadButton.isVisible());
    if (auto* peer = getPeer())
        o->setProperty ("mainWindow", (int64) (pointer_sized_int) peer->getNativeHandle());
    if (plugin != nullptr)
    {
        auto& d = plugin->data();
        static const char* names[] { "running", "notResponding", "crashed", "closedAfterFreeze", "failed", "ended" };
        o->setProperty ("status", names[(int) plugin->getStatus()]);
        o->setProperty ("phase", d.phase.load());
        o->setProperty ("pid", (int64) plugin->getProcessId());
        o->setProperty ("exitCode", String::toHexString ((int64) plugin->getExitCode()));
        o->setProperty ("error", plugin->getError());
        o->setProperty ("container", container != nullptr ? (int64) (pointer_sized_int) container->getHWND() : 0);
        o->setProperty ("editor", String (d.editorWidth) + "x" + String (d.editorHeight));
        o->setProperty ("blocks", (int64) d.audioBlocks.load());
        o->setProperty ("late", (int64) d.lateBlocks.load());
        o->setProperty ("busiest", d.busiest.load());
        o->setProperty ("peak", d.outputPeak.load());
        o->setProperty ("locked", d.locked.load());
        o->setProperty ("matchDb", d.matchDb.load());
        o->setProperty ("heardDb", d.heardDb.load());
        o->setProperty ("containerEnabled", container != nullptr && IsWindowEnabled ((HWND) container->getHWND()));
        o->setProperty ("saves", (int64) d.savedStates.load());
        auto* params = new DynamicObject();
        for (int i = 0; i < jmin (40, d.numParams.load()); ++i)
            params->setProperty (Identifier (String::fromUTF8 (d.params[i].name).replaceCharacter (' ', '_')), String::fromUTF8 (d.params[i].text));
        o->setProperty ("params", var (params));
    }
    o->setProperty ("command", lastCommand.upToFirstOccurrenceOf (" ", false, false).getIntValue());
    o->setProperty ("playing", playButton.getToggleState());
    o->setProperty ("tip", nowPanel.getMeaningAt (tipPosition));
    o->setProperty ("scanning", job.isScanning());
    o->setProperty ("hasScan", scan.result != nullptr);
    o->setProperty ("scanDate", scan.result != nullptr ? scan.result->date : String());
    o->setProperty ("progress", progressLabel.getText());
    o->setProperty ("scanButton", scanButton.getButtonText());
    o->setProperty ("now", nowPlainText);
    o->setProperty ("summaries", summariesDone);
    o->setProperty ("summaryBusy", step != SummaryStep::nothing);
    o->setProperty ("explanations", explanations.getPlainText());
    o->setProperty ("graphs", explanations.getNumGraphs());
    options.log.replaceWithText (JSON::toString (line, true));
}

void MainComponent::runTestCommands()
{
    // "<number> <command> [arguments]": the number makes each command run once
    const auto text = options.commands.loadFileAsString().trim();
    if (text.isEmpty() || text == lastCommand)
        return;
    lastCommand = text;
    const auto parts = StringArray::fromTokens (text, " ", "\"");
    const auto what = parts[1];
    if (what == "param" && plugin != nullptr)
    {
        plugin->data().paramIndex = parts[2].getIntValue();
        plugin->data().paramValue = parts[3].getFloatValue();
        ++plugin->data().paramChange;
    }
    else if (what == "reload")  reloadButton.triggerClick();
    else if (what == "open")    openPlugin (parts[2].unquoted(), false);
    else if (what == "play")    playButton.triggerClick();
    else if (what == "volume")  volumeSlider.setValue (parts[2].getDoubleValue());
    else if (what == "scan")    pressScan();
    else if (what == "cancel")  cancelButton.triggerClick();
    else if (what == "through") throughButton.triggerClick();
    else if (what == "details") detailsButton.triggerClick();
    else if (what == "graphs")  graphsButton.triggerClick();
    else if (what == "tiny")    tinyButton.triggerClick();
    else if (what == "tip")     tipPosition = { parts[2].getFloatValue(), parts[3].getFloatValue() };
    else if (what == "credits") showCredits();
    else if (what == "sound")   soundBox.setSelectedId (parts[2].getIntValue());
    else if (what == "tab")     explanations.setTab ((ExplanationView::Tab) parts[2].getIntValue());
    else if (what == "menu")    (parts[2].getIntValue() == 0 ? pluginBox : soundBox).showPopup();
    else if (what == "tipimage") // draws the box with a term's meaning into a picture beside the log
    {
        const auto meaning = nowPanel.getMeaningAt (tipPosition);
        auto& look = getLookAndFeel();
        const auto size = look.getTooltipBounds (meaning, {}, { 0, 0, 2000, 2000 });
        Image image (Image::RGB, jmax (1, size.getWidth()), jmax (1, size.getHeight()), true);
        {
            Graphics g (image);
            look.drawTooltip (g, meaning, size.getWidth(), size.getHeight());
        }
        FileOutputStream out (options.log.withFileExtension ("png"));
        PNGImageFormat().writeImageToStream (image, out);
    }
    else if (what == "setting")    explanations.selectSetting (parts[2].getIntValue());
    else if (what == "size")    getTopLevelComponent()->setSize (parts[2].getIntValue(), parts[3].getIntValue());
    else if (what == "quit")    JUCEApplicationBase::quit();
}

//==============================================================================
MainWindow::MainWindow (MainComponent::Options o)
    : DocumentWindow ("Sound Snoop", Desktop::getInstance().getDefaultLookAndFeel().findColour (backgroundColourId), allButtons)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new MainComponent (std::move (o)), true);
    setResizable (true, false);
    setResizeLimits (820, 480, 10000, 10000);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
}

void MainWindow::closeButtonPressed() { JUCEApplicationBase::quit(); }
