# Verification report, 1.1.0, 2026-12-16

1.1.0 changes: flat start without points, every point deletable, double-click adds on the line too, key filter off and 10 ms lookahead by default, scrolling, waveform height. Sanitizer runs and the pictures comparison below were made on 1.0.0.

Environment: Linux x86-64, JUCE 9.0.7. GCC 13 Release build of the plug-in, plus a clang 18 / libc++ build of the engine and plug-in test programs with address and undefined-behaviour sanitizers. Generated audio only.

**macOS (GitHub runner macos-15, arm64, first passed in run 49744833267; each release is built the same way): the Release build compiled, all three test programs passed, `auval` passed, and the .pkg installed and its VST3 passed the built-binary tests again. Nothing has been tested in Ableton Live or any other DAW.**

## Passed (automated, rerun with `ctest`)

| Area | Evidence |
|---|---|
| Trigger timing | Impulses at block offsets 0, 1, last and next block: same hit positions for blocks 32/64/127/256/1024 at 44.1/48/96 kHz and all lookaheads. Output peak at the reported latency exactly, in all oversampling modes and bypass |
| Gate envelope | External trigger, constant main: 0 dB at 100 ms, −24 at 170, −60 at 500, within 0.2 dB, at three rates and four modes |
| 0 ms recall | Whole target on the event sample, at several block offsets and during a running morph. No retrigger, latency unchanged |
| Sync one bar, 120 BPM | −6, −9.75, −18, −26.25, −30 dB within 0.01 dB, transport stopped and playing. The drawn curve equals the applied gain within 0.01 dB |
| Retarget half way | Continuous at −18 dB, fresh full duration. 500+ random interruptions: weights stay continuous and sum to 1 |
| Every division | All 21 note values and 1/2/4/8 bars move continuously; tempo change mid-morph accumulates beats |
| Unequal nodes | 3 to 15 nodes with six retriggers during the morph, within 0.02 dB of the formula |
| Shelf and Δ | H + Δ reconstructs X below −90 dBFS in every mode and rate (−117 dBFS or better at 44.1 kHz); the unity-shelf residual is zero |
| Key | Sweeping the key EQ leaves main bit-identical. Missing external key: no triggers, warning shown, no source change |
| Stress | 30 ms retriggers, 5 ms interruptions, mode/bypass/monitor automation, NaN and infinity input: finite, bounded, no C++ heap use in the audio call |
| Block independence | Blocks of 32, 127, 1024 and one whole-file block give bit-identical audio |
| Built VST3 file | Loaded through the raw VST3 API: automation offsets, two recalls in one block, one-bar morph, offline equals real time, state restore |
| State and banks | Full round trip including 0 ms; corrupt, newer or out-of-range data rejected before anything changes |
| Editor | All three views, menus opening, typed values, drags, undo per gesture, freeze, zoom, collapse ends monitoring. Opening, switching and zooming views leaves audio bit-identical |
| Threads | Concurrent edits, telemetry and audio: no data race reported by ThreadSanitizer (it does not model stand-alone fences) |

29 engine tests, 18 plug-in tests, 6 built-binary tests; no failures. The last two plug-in tests (heap use, menus) were added after the sanitizer run.

CPU on the build machine (two shared cores, stereo, 48 kHz, engine only): Off 0.5 %, 2× 0.9 %, 4× 1.4 %, 8× 2.4 % of real time. Not a Mac figure.

## Not tested

- `Build Contour.command` (only syntax-checked), and opening the installer on a Mac with Gatekeeper active. The package is not signed or notarised by Apple
- Ableton Live: compensation, sidechain routing, slot automation, real-time against exported prints, saving and reopening a set
- pluginval: a run was attempted, blocked by this workspace's permission system, and not repeated
- Real drum recordings. False triggers and missed soft hits are unknown; detector defaults are starting points
- VoiceOver, native file dialogs, click-through of menu items with a real mouse

## Known limitations

- Sample-accurate recalls are VST3 only; AU recalls start at the block boundary
- Zero lookahead opens as a step on the crossing sample, and a 0 ms recall is a step while audio is sounding. Both follow the brief and can click
- A deep cut with a high shelf frequency does not reach its full depth below 20 kHz, because the slope is 12 dB per octave
- With oversampling on at 44.1 kHz the filters roll off above about 20 kHz
- Retriggering needs the key to fall by the hysteresis amount first, so a hit inside a loud undecayed tail can be missed

## Choices where text and pictures differ

- Only the selected EQ tab is highlighted (picture 03 shows both). Headphones light only while monitoring
- The footer button shows Δ as the text asks; the picture shows a warning triangle
- Node times follow the text (140, 170, 350, 500 ms), so some sit slightly off the picture. −60 dB is drawn just above −∞ because it is not mute
- The Range slider reaches mute at its right end, so −60 dB sits near the middle
- The typeface is Inter
