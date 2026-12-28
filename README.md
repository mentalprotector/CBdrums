![CBdrums](banner.svg)

**English** · [Русский](README.ru.md)

# CBdrums · Drums for heavy music

A VST3 instrument for MIDI drums. Start with one of seven kits, dial in the attack with the close mics, then bring up **Near Room** and **Far Room** for depth.

> **[↓ Download CBdrums 0.1.10](https://cbdrums.94.140.224.220.sslip.io/)** · Windows and Linux ZIP

**0.1.10** · User interface refactoring.

[<img src="screenshots/kit-select.png" alt="CBdrums · Kit Select" width="49%">](screenshots/kit-select.png) [<img src="screenshots/mixer.png" alt="CBdrums · Mixer" width="49%">](screenshots/mixer.png)

**Windows x64** — extract the entire ZIP, close your DAW and run the EXE in `Windows-x64`. Allow 4.1 GB of free space. Setup installs the VST3, samples and reverb files. Add CBdrums to a track. Uninstalling from Windows Settings removes the plug-in and installed sounds and keeps your projects and presets.

**Linux x86_64** — keep `Library` and `Impulse Responses` together, run `sh ./CBdrums-0.1.10-Linux-x86_64.run` from `Linux-x86_64` and select `Library` in the plug-in.

## ♥ Inside the kit

| Tab | What you can do |
| --- | --- |
| Kit Select | Swap drums and cymbals across 13 kit pieces. |
| Humanize | Set separate lower and upper velocity offsets and pitch variation. Choose Dynamic, Raw or Hardcore in Sticking Humanize for fast snare and tom rolls. |
| Mixer | Balance 14 microphone channels or route them to your DAW. |
| Bus FX | Shape the sound with EQ, compression, saturation and reverb. |
| Keymap · Groups · Mapping · Wave | Assign MIDI notes, edit velocity layers and adjust sample playback. |

## 0.1.9 · Performance & Engine Improvements

- Reduced memory usage by up to 23% with lossless PCM packing.
- Reduced peak memory usage when switching drum models.
- Optimized DSP coefficient caching across all 16 mixer channels.
- Refactored the playback engine, sample storage and effects processing.
- Preserved audio fidelity, dynamics, transients and sample tails.
- Verified bit-identical audio output in regression tests.
- Preserved the existing VST3 plugin ID.

Memory benchmarks were performed on Linux with a fully loaded drum kit. Actual savings may vary depending on kit configuration.

## ♥ Build

Install CMake 3.22+, a C++20 compiler, Rust with Cargo and the [JUCE platform dependencies](https://github.com/juce-framework/JUCE/blob/8.0.6/docs/Linux%20Dependencies.md). CMake fetches JUCE 8.0.6 if JUCE 8 is unavailable locally.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target CBdrums_VST3
```

## ♥ Using your own build

1. Copy the complete `CBdrums.vst3` bundle from `build/CBdrums_artefacts/Release/VST3/` to your VST3 folder. On Linux use `~/.vst3/`.
2. Rescan plug-ins in your DAW and add **CBdrums** to a track.
3. If prompted, choose **Select library folder** and wait for loading to finish. Check **Keymap** against your MIDI part.

For custom layouts, place `cbdrums.tsv` at the library root. Use one row per microphone recording, with tab-separated fields in this order.

```text
relative NCW path    model    MIDI note    microphone    layer    take    turbo (0/1)
```

## ♥ License

[MIT](LICENSE) covers the project code. [JUCE](https://github.com/juce-framework/JUCE/blob/8.0.6/LICENSE.md) has its own license terms.
