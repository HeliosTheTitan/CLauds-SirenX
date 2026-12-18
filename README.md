# SirenX

A stereo algorithmic reverb from Solar Productions. SirenX runs as a VST3 or standalone application, with Audio Unit support on macOS.

![SirenX editor showing Modern with a two-second decay](Docs/SirenX.png)

## Start listening

Choose a sound from **Signature** in the preset menu. Try **Silver Thread** for a short, bright vocal plate, **Velvet Radio** for a darker chamber, **Polaris** for a wide sustained tail, or **Dry Ice** for percussion. The browser also includes the original 40 presets and a Default entry.

- On an insert, adjust **Mix** to taste. On an auxiliary return, set it to 100% after loading a preset.
- Click a numeric value to type it, or double-click the knob or slider to restore its default.
- In **Decay**, drag the gold onset to set pre-delay. Drag the blue handle to set the low-frequency decay time. The line shows the target 60 dB decay and the contours illustrate diffusion and damping. This is a schematic.
- In **Scope**, compare the mono sums of the input and the isolated wet return before mixing. The gold markers show the wet filter cutoffs. The IN and OUT meters track the greater peak of the two channels. The ducking meter shows gain reduction on the wet path.
- Switch between **A** and **B** to compare settings. The first switch copies the current settings. The arrow overwrites the other slot. The power button bypasses both slots. The active sound and preset name save with the session. The comparison slot lasts for the plugin instance.
- An asterisk marks edits to the selected preset. Resizing the window scales the entire panel.

**Session compatibility** — The original parameter IDs, ordering, ranges and automation curves are preserved. Older sessions receive defaults for the new controls. The new algorithm changes the sound of existing settings. To preserve exact recalls, keep a copy of the earlier plugin or print its return before upgrading.

## Signal path

Pre-delay feeds independent left and right all-pass diffusers, early reflection taps and a 16-line feedback delay network. A normalized Hadamard transform scatters returning energy. Each line has its own decay gain based on its travel time. **Damping** shortens treble decay inside the network. **Low Cut** and **High Cut** filter the return after the network.

**Plate** uses short paths with strong diffusion. **Vintage** increases modulation excursion and treble loss. **Modern** uses longer paths and a more open voicing. **Mod Rate** and **Mod Depth** control the movement of the delay taps. **Width** scales the wet side signal, and stereo-linked **Ducking** leaves space for the dry attack.

Delay storage is allocated during preparation. The audio thread reads parameters at block boundaries, ramps continuous changes and crossfades read heads for geometry and pre-delay changes. The North Star, wordmark and model icons live in `Source/Artwork.h`. The dial texture is rendered once per editor in `Source/CustomLookAndFeel.cpp`.

## Build and test

Use CMake 3.22 or newer and a C++17 compiler. CMake fetches JUCE 7.0.9. To use an existing checkout, add `-DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE` to the configure command. Linux needs pkg-config, ALSA, FreeType, X11, Xext, Xrandr, Xinerama and Xcursor development packages.

The existing build copies the VST3 to the user plugin directory. On Linux, use a temporary HOME during configuration to isolate test builds from installed versions.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSIRENX_BUILD_TESTS=ON
cmake --build build --config Release --target SirenX_Standalone SirenX_VST3 SirenXTests
ctest --test-dir build -C Release --output-on-failure
```

Find the standalone and plugin under `build/SirenX_artefacts/Release`. On macOS, build the additional `SirenX_AU` target. The six headless tests cover dry and bypass routing, impulse timing and decay, control response, ducking, automation and project recall.
