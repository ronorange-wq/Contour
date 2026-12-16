# Contour • Drum Gate 1.1.0

Triggered drum gate with two drawn one-shot envelopes: mint shapes broadband gain, orange shapes the cut of one dynamic high shelf. Eight scenes per bank, with sample-clocked morphing. VST3 first, Audio Unit second, Apple Silicon (arm64), macOS 12 or later.

The installer is made by `.github/workflows/macos.yml`: open the latest green run under Actions and download `Contour-Drum-Gate-installer`. It installs to `/Library/Audio/Plug-Ins` and replaces an earlier copy of Contour there.

## התקנה מהירה (Mac Studio M3)

1. לפתוח את הקובץ zip ולהעביר את התיקייה `Contour` לשולחן העבודה.
2. לפתוח Terminal ולהדביק: `bash ~/Desktop/Contour/Build\ Contour.command`
3. אם עולה חלון התקנה של כלי המפתחים של Apple, לאשר, לחכות לסיום ולהריץ שוב את אותה שורה.
4. הסקריפט בונה, מריץ בדיקות, ושואל אם להתקין. ללחוץ `y`.
5. ב‑Ableton: Settings ← Plug-Ins, להפעיל "Use VST3 Plug-In User Folders" וללחוץ Rescan.

## Build

Double-clicking `Build Contour.command` may be blocked by Gatekeeper for downloaded files; the Terminal line above avoids that. The script needs an internet connection (JUCE 9.0.7 is fetched at a pinned commit, and CMake 3.31.6 is fetched and checksum-verified if you have no CMake 3.24+). By hand:

    cmake -S . -B build-mac -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
    cmake --build build-mac --parallel
    ctest --test-dir build-mac --output-on-failure

Output: `build-mac/ContourDrumGate_artefacts/Release/VST3/Contour Drum Gate.vst3` and `.../AU/Contour Drum Gate.component`.
Install targets: `~/Library/Audio/Plug-Ins/VST3` and `~/Library/Audio/Plug-Ins/Components`. The build never installs anything, and the script never overwrites an installed copy. The bundles are ad-hoc signed for this Mac, not notarised.

No Mac toolchain at hand: push the folder to a GitHub repository of your own; `.github/workflows/macos.yml` builds on an arm64 Mac runner, runs the tests and `auval`, and uploads the installer.

## Ableton Live test steps

1. Put Contour on a snare track at 120 BPM. Play: the waveform restarts at each hit and the meter under Master fills from the right.
2. Edit slot 2 so it clearly differs (for example Range −20 dB). Set Transition to Sync, 1 bar. Click 2: sound, both curves, the EQ response and the numbers must move together for exactly one bar. Click 3 half way: it must continue from where it was.
3. Set Transition to ms and 0. Click 1 and 2: the change is immediate.
4. Automate `Slot` in an arrangement, then compare a real-time recording with an export.
5. External key: route a pad to Contour's Sidechain, open Advanced, Sidechain EQ, External. With no key routed a warning must appear and nothing may trigger.
6. Duplicate the dry track without Contour, set Range to 0 and shelf off, invert one track: they must cancel.
7. Save, close and reopen the set. Headphone and Δ monitoring must be off; everything else as saved.

## Using it

| Action | How |
|---|---|
| Add a point | Double-click anywhere in the plot, also on the line. Keep holding to drag it |
| Delete points | Select and press Delete. Cmd-A selects all; drag a box to select several; Option-click or right-click also delete |
| Bend / straighten | Drag a segment up or down / Option-click it |
| Zoom | Mouse wheel over the scope, the slider, or − and + |
| Scroll a zoomed view | Shift and the wheel, sideways scroll, drag the time ruler, or the bar under it |
| Waveform height | The vertical slider on the right (0 to +36 dB), or Option and the wheel. Display only |
| Fine adjustment | Hold Shift. Cmd bypasses snap |
| Type a value | Click a number. On a point: Enter, or right-click: `170, -24` |
| Reset a control | Double-click it |
| Choose a curve | Click it, or Gate / Dynamic High Shelf |
| Shelf on/off | The shelf icon inside its tab |
| Key filter | Off by default. Dragging HP or LP switches that edge on; click HP or LP for slope or bypass |
| Slot menu | Right-click a slot: rename, copy, paste, flat reset, Studio Snare curves. Keys 1–8 recall |

## Design notes

- **Latency** is constant: 10 ms (maximum lookahead) + 88 samples (oversampling filters). That is 568 samples at 48 kHz, in every mode and in bypass. Lookahead 0 does not mean zero latency.
- **Automation timing.** Slot recalls in VST3 use the host's sample offset; several recalls inside one block are honoured. JUCE drops those offsets, so `cmake/PatchJuceVst3.cmake` adds one call to its wrapper. In AU, and for recalls made by clicking, the recall starts at the next block. Other parameters are read once per block and smoothed over 10–20 ms. A recall at input sample *n* affects the audio that entered at *n*, so it stays aligned after delay compensation.
- **Scene parameters are 96 host parameters** (`s1_threshold` … `s8_release`), so automation always addresses a specific slot and never depends on which is active. Curves live in the plug-in state.
- **No points** means flat: the gate is open, also before the first hit. With points, the gate starts closed. A first point placed after 0 ms is approached from 0 dB at the hit; after the last point the level holds.
- **Morph.** One sample counter drives fixed weights for eight snapshots. Each slot's curve is evaluated at the same elapsed time, then mixed in dB; frequency mixes logarithmically. Mute mixes in linear amplitude. The editor draws with the same functions and the weights the audio thread last used.
- **Zero lookahead** opens on the crossing sample, which is a step by design. Use 1 ms or more for a ramp.
- **Detector.** A 12.5 ms peak hold bridges low-frequency cycles, followed by an adjustable release.
- **Compact** is the initial view; the first time Advanced is opened it shows High Shelf.

## Layout

`dsp/contour` portable C++20 engine, no JUCE • `plugin` processor and editor • `tests` engine, plug-in and built-binary tests • `docs/screenshots` renders of this build

## Licences

JUCE 9 is AGPLv3 or commercial. Private use is fine; before distributing the plug-in choose one. VST is a trademark of Steinberg. Inter font: SIL OFL (`resources/fonts/OFL-Inter.txt`).
