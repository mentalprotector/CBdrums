![CBdrums](banner.svg)

**English** · [Русский](README.ru.md)

# CBdrums · Drums for heavy music

A VST3 instrument for MIDI drums. Start with one of seven kits, dial in the attack with the close mics, then bring up **Near Room** and **Far Room** for depth.

> **[↓ Download CBdrums 0.1.4](https://cbdrums.94.140.224.220.sslip.io/)** · Prebuilt plugin via torrent or magnet  
> Bring your own compatible NCW samples. Samples and reverb impulses are separate from the code.

## ♥ Inside the kit

| Tab | What you can do |
| --- | --- |
| Kit Select | Swap drums and cymbals across 13 kit pieces. |
| Humanize | Set velocity and pitch variation for each piece. |
| Mixer | Balance 14 microphone channels or route them to your DAW. |
| Bus FX | Shape the sound with EQ, compression, saturation and reverb. |
| Keymap · Groups · Mapping · Wave | Assign MIDI notes, edit velocity layers and adjust sample playback. |

## ♥ Build

Install CMake 3.22+, a C++20 compiler, Rust with Cargo and the [JUCE platform dependencies](https://github.com/juce-framework/JUCE/blob/8.0.6/docs/Linux%20Dependencies.md). CMake fetches JUCE 8.0.6 if JUCE 8 is unavailable locally.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target CBdrums_VST3
```

## ♥ First hit

1. Copy the complete `CBdrums.vst3` bundle from `build/CBdrums_artefacts/Release/VST3/` to your VST3 folder. On Linux use `~/.vst3/`.
2. Rescan plug-ins in REAPER and add **CBdrums** to a track.
3. Choose **Select library folder** and wait for loading to finish. Check **Keymap** against your MIDI part.

For custom layouts, place `cbdrums.tsv` at the library root. Use one row per microphone recording, with tab-separated fields in this order.

```text
relative NCW path    model    MIDI note    microphone    layer    take    turbo (0/1)
```

## ♥ License

[MIT](LICENSE) covers the project code. [JUCE](https://github.com/juce-framework/JUCE/blob/8.0.6/LICENSE.md) has its own license terms.
