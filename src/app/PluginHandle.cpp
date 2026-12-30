#include "PluginHandle.h"

using namespace juce;

namespace
{
// The freeze warning. Plain Windows code, created and run entirely on the watcher thread.
class FreezeWarning
{
public:
    FreezeWarning (const String& name, HWND owner) : pluginName (name)
    {
        static const auto registered = []
        {
            WNDCLASSW c {};
            c.lpfnWndProc = proc;
            c.hInstance = GetModuleHandleW (nullptr);
            c.lpszClassName = L"PluginFreezeWarning";
            c.hbrBackground = (HBRUSH) (COLOR_BTNFACE + 1);
            c.hCursor = LoadCursorW (nullptr, MAKEINTRESOURCEW (32512));
            return RegisterClassW (&c);
        }();
        ignoreUnused (registered);

        const auto previous = SetThreadDpiAwarenessContext (DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        RECT o { 200, 200, 1000, 800 };
        if (owner != nullptr)
            GetWindowRect (owner, &o);
        const auto dpi = owner != nullptr ? GetDpiForWindow (owner) : 96u;
        auto px = [dpi] (int v) { return MulDiv (v, (int) jmax (96u, dpi), 96); };
        const int w = px (440), h = px (236);

        // Not owned by the main window: owning would tie this thread to the stuck one
        window = CreateWindowExW (WS_EX_TOPMOST | WS_EX_DLGMODALFRAME, L"PluginFreezeWarning", L"The plugin has stopped responding",
                                  WS_POPUP | WS_CAPTION, (o.left + o.right - w) / 2, (o.top + o.bottom - h) / 2, w, h,
                                  nullptr, nullptr, GetModuleHandleW (nullptr), nullptr);
        SetWindowLongPtrW (window, GWLP_USERDATA, (LONG_PTR) this);
        font = CreateFontW (-px (14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        label = CreateWindowExW (0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, px (18), px (16), px (395), px (108), window, nullptr, nullptr, nullptr);
        button = CreateWindowExW (0, L"BUTTON", L"Close the plugin now", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                  px (18), px (138), px (180), px (34), window, (HMENU) 1, nullptr, nullptr);
        SendMessageW (label, WM_SETFONT, (WPARAM) font, TRUE);
        SendMessageW (button, WM_SETFONT, (WPARAM) font, TRUE);
        SetThreadDpiAwarenessContext (previous);
    }

    ~FreezeWarning()
    {
        DestroyWindow (window);
        DeleteObject (font);
    }

    void update (int secondsLeft)
    {
        if (secondsLeft == shown)
            return;
        shown = secondsLeft;
        const auto text = pluginName + " has frozen. If it doesn't recover, it will be closed in " + String (secondsLeft)
                        + (secondsLeft == 1 ? " second" : " seconds") + ".\r\n\r\nThis app stays open, and you can reload the plugin with your latest saved settings.";
        SetWindowTextW (label, text.toWideCharPointer());
        ShowWindow (window, SW_SHOWNOACTIVATE);
    }

    bool closeNow = false;

private:
    static LRESULT CALLBACK proc (HWND h, UINT m, WPARAM w, LPARAM l)
    {
        if (m == WM_COMMAND && LOWORD (w) == 1)
        {
            if (auto* self = (FreezeWarning*) GetWindowLongPtrW (h, GWLP_USERDATA))
                self->closeNow = true;
            return 0;
        }
        return DefWindowProcW (h, m, w, l);
    }

    String pluginName;
    HWND window = nullptr, label = nullptr, button = nullptr;
    HFONT font = nullptr;
    int shown = -1;
};

void pumpMessages()
{
    MSG m;
    while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage (&m);
        DispatchMessageW (&m);
    }
}

String makeMemoryName()
{
    static std::atomic<int> counter { 0 };
    return "Local\\SoundSnoopLive_" + String ((int64) GetCurrentProcessId()) + "_" + String (++counter);
}

constexpr UINT frozenExitCode = 0xF02E;
} // namespace

//==============================================================================
static String& lastMemoryName()
{
    static String name;
    return name;
}

PluginHandle::PluginHandle (const Options& o)
    : shared (lastMemoryName() = makeMemoryName(), true), mainWindow (o.mainWindow), startedAt (nowMs())
{
    auto& s = *shared.get();
    s.parentProcessId = GetCurrentProcessId();
    s.parentWindow = (uint64) (pointer_sized_uint) o.container;
    copyText (s.pluginPath, o.pluginPath);
    copyText (s.statePath, o.stateFile.getFullPathName());
    copyText (s.soundPath, o.soundPath);
    s.restoreState = o.restoreState ? 1 : 0;
    s.playing = o.playing ? 1 : 0;
    s.usePlugin = o.usePlugin ? 1 : 0;
    s.volumeDb = o.volumeDb;
    s.locked = o.locked ? 1 : 0;
    s.windowBeat = nowMs();

    // The job closes the plugin process if this app ever dies
    job = CreateJobObjectW (nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits {};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_BREAKAWAY_OK;
    SetInformationJobObject (job, JobObjectExtendedLimitInformation, &limits, sizeof (limits));

    const auto exe = File::getSpecialLocation (File::currentExecutableFile).getFullPathName();
    const auto command = "\"" + exe + "\" --live=" + lastMemoryName();
    std::wstring line (command.toWideCharPointer());
    STARTUPINFOW si { sizeof (si) };
    PROCESS_INFORMATION pi {};
    if (CreateProcessW (exe.toWideCharPointer(), line.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr, nullptr, &si, &pi))
    {
        AssignProcessToJobObject (job, pi.hProcess);
        ResumeThread (pi.hThread);
        CloseHandle (pi.hThread);
        process = pi.hProcess;
        processId = pi.dwProcessId;
        stopEvent = CreateEventW (nullptr, TRUE, FALSE, nullptr);
        watcher = std::thread ([this] { watch(); });
    }
    else
    {
        copyText (s.message, "Windows couldn't start the plugin process.");
        status = Status::failed;
    }
}

PluginHandle::~PluginHandle()
{
    shared->quit = 1;
    if (stopEvent != nullptr)
        SetEvent (stopEvent);

    if (process != nullptr)
    {
        // The plugin's window lives inside ours, so keep handling messages while it closes
        const auto deadline = nowMs() + 3000;
        while (nowMs() < deadline)
        {
            const auto r = MsgWaitForMultipleObjects (1, &process, FALSE, 50, QS_SENDMESSAGE);
            if (r == WAIT_OBJECT_0)
                break;
            MSG m;
            PeekMessageW (&m, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE); // lets sent messages through
        }
        if (WaitForSingleObject (process, 0) != WAIT_OBJECT_0)
        {
            TerminateProcess (process, frozenExitCode);
            WaitForSingleObject (process, 2000);
        }
    }

    if (watcher.joinable())   watcher.join();
    if (process != nullptr)   CloseHandle (process);
    if (job != nullptr)       CloseHandle (job);
    if (stopEvent != nullptr) CloseHandle (stopEvent);
}

uint64 PluginHandle::stuckForMs() const
{
    const auto now = nowMs();
    auto since = [now] (uint64 t) { return t != 0 && now > t ? now - t : 0; };
    const auto window = since (shared->windowBeat);

    if (shared->phase != (int) Phase::running)
        return window > loadWarnAfterMs - warnAfterMs ? window - (loadWarnAfterMs - warnAfterMs) : 0; // loading can be slow
    return jmax (window, since (shared->audioEntered));
}

void PluginHandle::watch()
{
    std::unique_ptr<FreezeWarning> warning;
    uint64 warnedAt = 0;
    bool closedByUs = false;
    const HANDLE handles[] { process, stopEvent };

    for (;;)
    {
        const auto r = MsgWaitForMultipleObjects (2, handles, FALSE, 100, QS_ALLINPUT);
        pumpMessages();

        if (r == WAIT_OBJECT_0)
            break;
        if (r == WAIT_OBJECT_0 + 1)
            return; // we are closing it on purpose

        if (stuckForMs() < warnAfterMs)
        {
            if (warning != nullptr)
            {
                warning.reset();
                status = Status::running;
            }
            continue;
        }

        if (warning == nullptr)
        {
            status = Status::notResponding;
            warnedAt = nowMs();
            const auto name = String::fromUTF8 (shared->pluginName);
            warning = std::make_unique<FreezeWarning> (name.isNotEmpty() ? name : String ("The plugin"), mainWindow);
        }

        const auto waited = (int) (nowMs() - warnedAt);
        warning->update (jmax (0, (closeAfterMs - waited + 999) / 1000));
        if (waited >= closeAfterMs || warning->closeNow)
        {
            closedByUs = true;
            TerminateProcess (process, frozenExitCode); // a frozen process can't close itself
            WaitForSingleObject (process, 5000);
            break;
        }
    }

    warning.reset();
    DWORD code = 0;
    GetExitCodeProcess (process, &code);
    exitCode = code;
    if (closedByUs)                                   status = Status::closedAfterFreeze;
    else if (shared->phase == (int) Phase::failed)    status = Status::failed;
    else                                              status = Status::crashed;
}
