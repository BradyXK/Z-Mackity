**New in 0.3.0:** the macOS builds are signed with an Apple Developer ID and notarized by Apple, so they install and open without Gatekeeper warnings or the `xattr` workaround. The Standalone app now asks for microphone access the first time it opens an input. The sound and features are unchanged from 0.2.0.

## Downloads

| | File | Formats |
|---|---|---|
| macOS (Apple Silicon + Intel) | `Z-Mackity-*-macOS.zip` | CLAP, VST3, AU, Standalone |
| Windows (64-bit) | `Z-Mackity-*-Windows.zip` | CLAP, VST3, Standalone |

Each zip contains an `INSTALL.txt` with step-by-step instructions.

**Upgrading from 0.1.0** (skip this if you're on 0.2.0): the AU is now a MIDI-controlled effect (`aumf`) so it can take MIDI for the LFO retrigger. Projects that used the 0.1.0 AU need it re-inserted; in Logic it's under *Audio Units → MIDI-controlled Effects*. VST3 and CLAP projects are unaffected. Feedback is now scaled by the Drive and Level settings, so saved settings with feedback and high drive will sound tamer than before.

**macOS:** the plugins are signed with an Apple Developer ID and notarized by Apple, so macOS opens them without warnings. Copy them into `~/Library/Audio/Plug-Ins/` (`CLAP/`, `VST3/`, `Components/` for the AU) and rescan in your DAW.

**Windows:** copy `Z-Mackity.vst3` to `C:\Program Files\Common Files\VST3\` and/or `Z-Mackity.clap` to `C:\Program Files\Common Files\CLAP\`, then rescan in your DAW.

Z-Mackity is free software under the GNU AGPLv3; the source for this release is attached below.
