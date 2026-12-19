# Z-Mackity

[![Build and test](https://github.com/BradyXK/Z-Mackity/actions/workflows/build.yml/badge.svg)](https://github.com/BradyXK/Z-Mackity/actions/workflows/build.yml)

A morphing Airwindows Z-plane filter (lowpass → bandpass → highpass) feeding Airwindows Mackity distortion, with a tempo-synced LFO. CLAP, AU, VST3 and Standalone, built with JUCE 9.

By BradyXK Designs.

![Z-Mackity](docs/screenshot.png)

## Signal flow

```
input → (+) → Z morph filter → Mackity ─┬→ post Z morph filter ─→ blend (Post Amount) → mix with dry → output
         ↑    (LP/BP/HP, 1–4 stages)    │   (independent LP/BP/HP)
         └──────── × Feedback ──────────┘   (30 Hz highpass + soft limit in the loop)

LFO → one of: Cutoff, Morph, Mackity Drive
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
| | Depth | At 100%: Cutoff ±4 octaves, Morph ±50%, Drive ±24 dB |
| | Target | Cutoff, Morph or (Mackity) Drive |
| Master | Mix, Output | Dry/wet blend and final level |
| Post filter | Amount | Blends a second, independent Z filter in after Mackity (0% = off) |
| | Cutoff, Morph, Poles | Same as the main filter, set independently |
| Feedback | Feedback | Sends Mackity's output back into the main filter's input. Near 100% a bandpass self-oscillates and keeps sounding with no input |

## DSP notes

- **Filter**: ported from ZLowpass2, ZBandpass2 and ZHighpass2. The three share one topology, so the morph blends their numerators over a shared denominator (blended Q). That's equivalent to crossfading the outputs of one filter, so mid-morph settings have no phase cancellation. Each type's clip factor is derived from the knob position the original would need for that cutoff. The originals' cutoff-dependent input trim made the output ~25 dB louder as the filter opened; the output is compensated, so cutoff sweeps hold their level, but the internal clipping still behaves as in the originals. See [Source/dsp/ZMorphFilter.h](Source/dsp/ZMorphFilter.h).
- **Mackity**: a straight port. The only change is a cap on the lowpass at 0.45× the sample rate, which keeps it stable below 42.6 kHz. See [Source/dsp/MackityStage.h](Source/dsp/MackityStage.h).
- The DSP headers in `Source/dsp/` don't use JUCE.

## Building

Needs CMake 3.22+ and Xcode (macOS). JUCE comes from `~/JUCE/install` if it's there, otherwise CMake downloads 9.0.7. CLAP support comes from [clap-juce-extensions](https://github.com/free-audio/clap-juce-extensions), which CMake downloads at a pinned commit.

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Builds are copied to `~/Library/Audio/Plug-Ins/{CLAP,Components,VST3}` automatically. Add `-DZMACKITY_COPY_PLUGINS=OFF` to skip that.

GitHub Actions builds and tests every push on macOS and Windows. See [.github/workflows/build.yml](.github/workflows/build.yml).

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
