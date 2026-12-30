// Windows' own functions, included the same way everywhere.
#pragma once

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
 #define WIN32_LEAN_AND_MEAN // the full header redefines words that JUCE uses
#endif
#include <windows.h>
#include <realtimeapiset.h>
#undef small

// Handles every window message that is waiting for the current thread
inline void pumpWindowsMessages()
{
    MSG m;
    while (PeekMessageW (&m, nullptr, 0, 0, PM_REMOVE))
    {
        TranslateMessage (&m);
        DispatchMessageW (&m);
    }
}
