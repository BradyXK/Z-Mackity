# Z-Mackity

[![Build and test](https://github.com/BradyXK/Z-Mackity/actions/workflows/build.yml/badge.svg)](https://github.com/BradyXK/Z-Mackity/actions/workflows/build.yml)

A morphing Airwindows Z-plane filter (lowpass → bandpass → highpass) feeding Airwindows Mackity distortion, with a tempo-synced LFO. CLAP, AU, VST3 and Standalone, built with JUCE 9.

By BradyXK Designs.

![Z-Mackity](docs/screenshot.png)

## Download

Prebuilt plugins for macOS (Apple Silicon + Intel) and Windows are on the [Releases page](https://github.com/BradyXK/Z-Mackity/releases). Each zip has an `INSTALL.txt`.

The macOS builds aren't signed with a paid Apple Developer ID, so after unzipping you need to clear the download quarantine flag before your DAW will load them:

```bash
xattr -dr com.apple.quarantine ~/Downloads/Z-Mackity-*-macOS
```

## Signal flow

Three routing modes. Feedback always comes from Mackity's output, through a 30 Hz highpass and soft limiter.

```
Serial          in (+fb) → Filter 1 → Mackity → Filter 2 (blended in by Amount) → out
Parallel        in (+fb) ─┬→ Filter 1 ─┐
                          └→ Filter 2 ─┴→ balance + sum → Mackity → out
Dirty + Clean   in (+fb) → Filter 1 → Mackity ─┐
                in ──────→ Filter 2 (clean) ───┴→ balance + sum → out

LFO → Cutoff or Morph of Filter 1, Filter 2 or both; Mackity Drive; or Feedback
```

## Controls

| Section | Control | What it does |
|---|---|---|
| Filter | Cutoff | 20 Hz – 20 kHz |
| | Morph | 0% lowpass, 50% bandpass, 100% highpass, crossfading in between |
| | Poles | 1–4 cascaded stages (12–48 dB/oct); fractional values fade the next stage in |
| | Drive | Gain into the filter's input clip and internal stage clips |
| | Level | Filter output level |
| Mackity | On | Bypasses Mackity with a click-free crossfade |
| | Drive | Mackity "In Trim": 0 dB matches the Airwindows default, +40 dB is its maximum |
| | Out | Mackity "Out Pad" |
| LFO | Sync | Tempo-synced divisions (4 bars to 1/32 triplet). Phase locks to the host's beat while it plays |
| | Rate | Division when synced, 0.02–20 Hz when free |
| | Shape | Sine, Triangle, Saw Up, Saw Down, Square, S&H |
| | Depth | At 100%: Cutoff ±4 octaves, Morph ±50%, Drive ±24 dB, Feedback ±50% |
| | Target | Cutoff, Morph, (Mackity) Drive or Feedback |
| | Filter | For Cutoff and Morph: Filter 1, Filter 2, or Both (both move by the same amount from their own settings) |
| Master | Mix, Output | Dry/wet blend and final level |
| Header | Oversampling | Off, 2x (default), 4x or 8x. Runs both filters, Mackity and the feedback loop at that multiple of the host rate to cut aliasing. Adds a small latency (at 48 kHz: 49, 61 or 65 samples), reported to the host; the dry signal is delayed to match |
| Filter 2 | Routing | Serial, Parallel or Dirty + Clean (switching fades briefly so it doesn't click) |
| | Amount / Balance | Serial: how much of Filter 2 is blended in after Mackity (0% = off). Parallel modes: balance between the two paths; at 50% both play at full level, at 0% only Filter 1 |
| | Cutoff, Morph, Poles | Same as Filter 1, set independently |
| Feedback | Feedback | Sends Mackity's output back into the main filter's input. Near 100% a bandpass self-oscillates and keeps sounding with no input |

## Presets

The bar at the top saves and recalls named presets: **<** / **>** step through them, clicking the name opens the preset menu (Default, your presets, Save As…, Delete, Open Presets Folder) and **SAVE** saves over the current preset, or asks for a name if it hasn't been saved yet. A `*` after the name means there are unsaved changes.

Presets are XML files (`.zmpreset`) in:

- macOS: `~/Library/Audio/Presets/BradyXK Designs/Z-Mackity/`
- Windows: `%APPDATA%\BradyXK Designs\Z-Mackity\Presets\`

They hold every setting except Oversampling, so loading a preset never changes latency. Settings missing from a preset file (for example one saved by an older version) load as their defaults. DAW sessions remember which preset was loaded.

## DSP notes

- **Filter**: ported from ZLowpass2, ZBandpass2 and ZHighpass2. The three share one topology, so the morph blends their numerators over a shared denominator (blended Q). That's equivalent to crossfading the outputs of one filter, so mid-morph settings have no phase cancellation. Each type's clip factor is derived from the knob position the original would need for that cutoff. The originals' cutoff-dependent input trim made the output ~25 dB louder as the filter opened; the output is compensated, so cutoff sweeps hold their level, but the internal clipping still behaves as in the originals. See [Source/dsp/ZMorphFilter.h](Source/dsp/ZMorphFilter.h).
- **Mackity**: a straight port. The only change is a cap on the lowpass at 0.45× the sample rate, which keeps it stable below 42.6 kHz. See [Source/dsp/MackityStage.h](Source/dsp/MackityStage.h).
- **Oversampling**: JUCE's linear-phase half-band FIR filters. The LFO and parameter smoothing run at the host rate; filter coefficients are worked out once per host sample and reused for the oversampled ones. The Airwindows trim and clip factor are always worked out at the host rate, so the tone stays the same at every setting and only the aliasing changes. With a 15 kHz tone into Mackity at +30 dB (48 kHz), the loudest alias sits at −10 dB (off), −19 dB (2x), −28 dB (4x) and −60 dB (8x) relative to the tone.
- The DSP headers in `Source/dsp/` don't use JUCE.

## Building

Needs CMake 3.22+ and Xcode (macOS). JUCE comes from `~/JUCE/install` if it's there, otherwise CMake downloads 9.0.7. CLAP support comes from [clap-juce-extensions](https://github.com/free-audio/clap-juce-extensions), which CMake downloads at a pinned commit.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Builds are copied to `~/Library/Audio/Plug-Ins/{CLAP,Components,VST3}` automatically. Add `-DZMACKITY_COPY_PLUGINS=OFF` to skip that.

GitHub Actions builds and tests every push on macOS and Windows. See [.github/workflows/build.yml](.github/workflows/build.yml).

### Releasing

Bump `VERSION` in `project(ZMackity ...)` in `CMakeLists.txt`, commit, then push a matching tag:

```bash
git tag v0.1.0
git push origin v0.1.0
```

[.github/workflows/release.yml](.github/workflows/release.yml) builds a universal macOS binary and a Windows binary, runs the tests, packages each with [scripts/package-macos.sh](scripts/package-macos.sh) / [scripts/package-windows.ps1](scripts/package-windows.ps1) and publishes a GitHub release with both zips. The release fails if the tag doesn't match the CMake version.

## Tests

```bash
ctest --test-dir build -C Release --output-on-failure              # runs all of the below except auval

./build/ZMackityDspTest                                              # filter/Mackity/LFO maths
./build/ZMackityHarness_artefacts/Release/ZMackityHarness build      # host sync, random-parameter run, GUI snapshots → build/*.png
auval -v aufx Zmk1 Bxkd                                              # Apple AU validation
./build/ZMackityClapTest build/ZMackity_artefacts/Release/CLAP/Z-Mackity.clap   # loads the CLAP, lists params, processes audio
```

## License

Z-Mackity is licensed under the [GNU AGPLv3](LICENSE).

The filter and distortion algorithms are ported from [Airwindows](https://www.airwindows.com/) by Chris Johnson, under the MIT license. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
