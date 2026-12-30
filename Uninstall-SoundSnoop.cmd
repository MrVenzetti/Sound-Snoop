@echo off
rem Removes Sound Snoop. Put this file beside SoundSnoop.exe. It deletes only files the app is made of or has saved itself, by name.
setlocal
title Uninstall Sound Snoop
set "APP=%~dp0"

echo.
echo   UNINSTALL SOUND SNOOP
echo.
if not exist "%APP%SoundSnoop.exe" if not exist "%APP%Sound Snoop data" goto nothing

echo   1  Remove the app, keep my saved plugin settings and scans
echo   2  Remove the app AND my saved plugin settings and scans
echo   3  Cancel
echo.
choice /c 123 /n /m "  Press 1, 2 or 3: "
if errorlevel 3 goto cancelled
if errorlevel 2 goto everything
set "DATA=keep"
goto remove

:everything
echo.
choice /c YN /n /m "  Your settings and scans can't be brought back. Are you sure? Press Y or N: "
if errorlevel 2 goto cancelled
set "DATA=delete"

:remove
rem The app goes first: Windows refuses while it is open, and then nothing else is touched
if exist "%APP%SoundSnoop.exe" del /f /q "%APP%SoundSnoop.exe" >nul 2>&1
if exist "%APP%SoundSnoop.exe" goto open
if "%DATA%"=="keep" goto kept

del /f /q "%APP%Sound Snoop data\scans\*.scan" >nul 2>&1
rd "%APP%Sound Snoop data\scans" >nul 2>&1
del /f /q "%APP%Sound Snoop data\*.pluginstate" >nul 2>&1
rd "%APP%Sound Snoop data" >nul 2>&1
echo.
if exist "%APP%Sound Snoop data" goto leftover
echo   Done. Sound Snoop and its saved settings and scans are removed.
goto done

:kept
echo.
echo   Done. Sound Snoop is removed. Your settings and scans are still in:
echo   "%APP%Sound Snoop data"

:done
echo   You can delete this file too.
goto end

:leftover
echo   Sound Snoop is removed, but some files could not be deleted or are not from the app. They are still in:
echo   "%APP%Sound Snoop data"
goto end

:open
echo.
echo   Sound Snoop could not be removed. It is probably still open.
echo   Close it and run this again. Nothing was deleted.
goto end

:nothing
echo   SoundSnoop.exe is not in this folder. Put this file beside it and try again.
goto end

:cancelled
echo.
echo   Cancelled. Nothing was deleted.

:end
echo.
pause
