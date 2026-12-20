## Downloads

| | File | Formats |
|---|---|---|
| macOS (Apple Silicon + Intel) | `Z-Mackity-*-macOS.zip` | CLAP, VST3, AU, Standalone |
| Windows (64-bit) | `Z-Mackity-*-Windows.zip` | CLAP, VST3, Standalone |

Each zip contains an `INSTALL.txt` with step-by-step instructions.

**Upgrading from 0.1.0:** the AU is now a MIDI-controlled effect (`aumf`) so it can take MIDI for the LFO retrigger. Projects that used the 0.1.0 AU need it re-inserted; in Logic it's under *Audio Units → MIDI-controlled Effects*. VST3 and CLAP projects are unaffected. Feedback is now scaled by the Drive and Level settings, so saved settings with feedback and high drive will sound tamer than before.

**macOS:** these builds aren't signed with a paid Apple Developer ID, so macOS quarantines them when downloaded and DAWs won't load them until you clear the flag. Unzip, then in Terminal:

```
xattr -dr com.apple.quarantine ~/Downloads/Z-Mackity-*-macOS
```

Then copy the plugins into `~/Library/Audio/Plug-Ins/` (`CLAP/`, `VST3/`, `Components/` for the AU) and rescan in your DAW.

**Windows:** copy `Z-Mackity.vst3` to `C:\Program Files\Common Files\VST3\` and/or `Z-Mackity.clap` to `C:\Program Files\Common Files\CLAP\`, then rescan in your DAW.

Z-Mackity is free software under the GNU AGPLv3; the source for this release is attached below.
