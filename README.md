```text
 ____    ___   _   _  _   _  ____
/ ___|  / _ \ | | | || \ | ||  _ \
\___ \ | | | || | | ||  \| || | | |
 ___) || |_| || |_| || |\  || |_| |
|____/  \___/  \___/ |_| \_||____/
 ____   _   _   ___    ___   ____
/ ___| | \ | | / _ \  / _ \ |  _ \
\___ \ |  \| || | | || | | || |_) |
 ___) || |\  || |_| || |_| ||  __/
|____/ |_| \_| \___/  \___/ |_|
```

# Sound Snoop

Opens one VST3 effect at a time, lets you hear it, and explains what each knob really does to the sound, based on its own measurements. It works offline, with no account and no AI.

## Download and run

You need a 64-bit Windows 10 or 11 PC and at least one VST3 effect. Nothing else has to be installed.

1. Open the [Releases page](https://github.com/MrVenzetti/Sound-Snoop/releases) and download `SoundSnoop.exe`.
2. Put it in a folder of its own, such as `Documents\Sound Snoop`.
3. Double-click it.

It keeps its scans and the latest settings of the plugins you open in a folder called `Sound Snoop data` beside the EXE. To remove Sound Snoop, delete both. Keep that folder to yourself, because saved plugin settings can contain licence details.

### If Windows warns you or blocks it

The EXE isn't signed, because signing certificates cost money. Windows may therefore say "Windows protected your PC" and show an unknown publisher. If you downloaded it from this project's Releases page and want to run it, click **More info**, then **Run anyway**.

Some PCs have Smart App Control or company rules that block unsigned programs with no such button. Please don't switch off your protection for this. You can build the app from the source instead, but strict settings may block that too.

## Use it

1. **Choose a plugin** at the top left, or press **Find...**. Its own window opens inside the app.
2. **Choose a sound** and press **Play**. Each sound says what it's good for.
3. **With plugin / Without plugin** switches between the two at equal volume.
4. **Press Scan.** The plugin is locked until the scan ends. Your settings stay as they are. **Cancel** stops the scan and throws it away.
5. **Read the list:** one short line per knob. Three buttons add more:
   - **Details:** all measurements and how each knob was tested.
   - **Graphs:** the same as pictures. The dashed line is where the knob is now.
   - **Tiny changes:** changes probably too small to hear.
6. **Turn a knob:** the top of the list shows what it does at that position. "Whole plugin now" updates when you stop turning.
7. **Hover over a dotted word** to see what it means.

Scans are remembered. **Scan again** makes a new one and says whether it matches the last.

If the plugin crashes, press **Reload plugin** to get it back with your latest settings. If it freezes, a warning appears and it is closed after 30 seconds unless it recovers.

## What it can't tell yet

- **Three or more knobs together:** knobs are tested alone and in pairs only.
- **Between the tested points:** smooth knobs are tested every 5%, and pairs at up to 3 positions per knob.
- **Presets:** they are skipped, because they move other knobs.
- **Special cases of an effect:** how sharp a filter is (Q), how much feedback a delay has per repeat, and small volume or tone changes while the pitch is wobbling. Chorus has never been tested with a known example.
- **Plugins that react to unusual sound:** it tests with tones, noise and one voice, not with drums or whole songs. Sidechain inputs aren't tested.
- **Trial versions:** they can't be recognised. The app only warns if the volume jumps between identical tests.
- **Very large plugins:** hundreds of knobs take hours, and a cancelled scan can't be continued.
- **Late crashes:** if a plugin crashes only a while after a knob was moved, the wrong test may be blamed.
- **Your plugin:** the results were checked closely on one commercial compressor and on test effects with known answers. Other plugins should open and play, but few have been scanned.
- **Whether it sounds good:** it measures changes, not taste.

Not supported: synths, VST2, several plugins in a row, recording, and your own sound files.

## Build it from the source

1. Install [Visual Studio Community](https://visualstudio.microsoft.com/) with **Desktop development with C++**. It is free for individuals.
2. Download this project's source and unzip it to a short path, such as `C:\build\Sound-Snoop`.
3. Open PowerShell in that folder and run:

   ```powershell
   powershell -ExecutionPolicy Bypass -File .\build.ps1
   ```

The script downloads JUCE 9.0.7 (about 40 MB) the first time. The finished program is `dist\SoundSnoop.exe`.

For the automatic tests, add `-Tests` to that command. Then run the scripts in `tests`, such as `test_app.ps1 -Part example` and `test_failures.ps1`. They use two small test effects built from this project, not your own plugins.

## Credits and licences

- **Sound Snoop's own source code:** [MIT](LICENSE).
- **The finished EXE:** AGPLv3 as a whole, because it contains JUCE, which is used under that licence. If you share a changed version of the program, you must share its source too.
- **The recordings:** Creative Commons licences, listed in [CREDITS.md](CREDITS.md).

VST is a trademark of Steinberg Media Technologies GmbH. This project is not connected with Steinberg.
