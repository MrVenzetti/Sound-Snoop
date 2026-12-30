# Credits

The MIT licence in [LICENSE](LICENSE) covers Sound Snoop's own source code only. Everything below keeps its own licence.

## Sound recordings

| File in `assets/sounds` | Original | Made by | Licence |
|---|---|---|---|
| `voice_singing.wav` | `f1_dona_straight.wav`, [VocalSet](https://zenodo.org/records/1442513) | Julia Wilkins, Prem Seetharaman, Alison Wahl, Bryan Pardo | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `voice_speaking.wav` | `m3_row_spoken.wav`, [VocalSet](https://zenodo.org/records/1442513) | Julia Wilkins, Prem Seetharaman, Alison Wahl, Bryan Pardo | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| `drums.wav` | [Drum loop (Carrai Pass).wav](https://commons.wikimedia.org/wiki/File:Drum_loop_(Carrai_Pass).wav), Wikimedia Commons | Pannage | [CC BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/) |
| `bass.ogg` | [Fingerstyle Bass line over an Am chord progression.ogg](https://commons.wikimedia.org/wiki/File:Fingerstyle_Bass_line_over_an_Am_chord_progression.ogg), Wikimedia Commons | Serolillo | [CC BY 2.5](https://creativecommons.org/licenses/by/2.5/) |
| `guitar_acoustic.wav` | `00_Funk1-114-Ab_comp_mic.wav`, [GuitarSet](https://zenodo.org/records/3371780) | Qingyang Xi, Rachel M. Bittner, Johan Pauwels, Xuzhou Ye, Juan P. Bello | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |

The drum loop is share-alike: if you change it, share your version under the same licence.

These files are unchanged apart from being renamed. The app converts the sample rate and adds very short fades while playing.

The chords, clicks, tones and noise are not recordings. The app makes them itself (`src/app/SoundLibrary.cpp`).

The app icon (`assets/icon.png`) was drawn for this project and is covered by the MIT licence.

## Font

- [Libre Franklin](https://github.com/googlefonts/Libre-Franklin), by the Libre Franklin Project Authors, used under the [SIL Open Font License 1.1](https://openfontlicense.org). The licence text is also in `assets/fonts`.

## Software

- [JUCE 9.0.7](https://juce.com), used under the [AGPLv3](https://www.gnu.org/licenses/agpl-3.0.en.html). JUCE is not stored in this repository; `build.ps1` downloads it. Because the finished program contains JUCE, **the EXE as a whole is covered by the AGPLv3**.
- VST3 SDK by Steinberg, included with JUCE, MIT licence. VST is a trademark of Steinberg Media Technologies GmbH.
- Smaller libraries included with JUCE: zlib, HarfBuzz, SheenBidi, LunaSVG, PlutoVG, libpng, libwebp, jpeglib, FLAC, libogg, libvorbis, Opus, opusfile and libopusenc.

The full licence texts are in [THIRD_PARTY_LICENCES.txt](THIRD_PARTY_LICENCES.txt), and under **Credits** in the app.
