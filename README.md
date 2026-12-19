# SirenX

A stereo algorithmic reverb from Solar Productions. SirenX runs as a VST3 or standalone application, with Audio Unit support on macOS.

![SirenX editor showing Modern with a two-second decay](Docs/SirenX.png)

## Start listening

Choose a sound from **Signature** in the preset menu. Try **Silver Thread** for a short, bright vocal plate, **Velvet Radio** for a darker chamber, **Polaris** for a wide sustained tail, or **Dry Ice** for percussion. The browser also includes the original 40 presets and a Default entry. The **Extended** group demonstrates three new sounds. North Atlantic pairs a 13.5-second tail with tighter bass, Stone Nave sustains the bass, and Near Field brings early reflections forward.

- On an insert, adjust **Mix** to taste. On an auxiliary return, set it to 100% after loading a preset.
- Click a numeric value to type it, or double-click the knob or slider to restore its default.
- In **Decay**, drag the gold onset to set pre-delay. Drag the blue handle to set the main decay time from 0.1 to 15 seconds. The line shows the target 60 dB decay and the contours illustrate diffusion and damping. The time axis scales continuously with Decay. Pre-Delay shifts the entire envelope without changing the time scale.
- In **Scope**, compare the input (gray) with the isolated wet return before mixing (blue). Drag the yellow handles to change Low Cut and High Cut. The yellow curve shows the combined filter gain in dB. Shaded regions and yellow frequency labels mark the bands beyond the cutoffs.
- Switch between **A** and **B** to compare settings. The first switch copies the current settings. The arrow overwrites the other slot. The power button bypasses both slots. The active sound and preset name save with the session. The comparison slot lasts for the plugin instance.
- An asterisk marks edits to the selected preset. Resizing the window scales the entire panel.

![Scope with input and wet spectra and the yellow 18 dB/oct filter response](Docs/SirenX-scope.png)

**Reading the scope** — The gray and blue traces span −90 to 0 dBFS in 18 dB steps. Each frequency band shows the stronger of the two stereo channels, so opposite-polarity signals stay visible. A steady −18 dBFS sine peaks at the first grid line below zero. The IN and OUT meters measure the peak of the entire signal across both channels. A chord can read higher on the input meter than any one of its notes on the scope. OUT includes the dry/wet mix. The ducking meter shows gain reduction on the wet return.

**Session compatibility** — The revised engine keeps parameter IDs, ranges and preset order from the 15-second version. Sessions recall their settings, but reflection timing, brightness and stereo movement will sound different. For an exact recall of an older mix, keep its original plugin build or print the wet stems first. When upgrading from the earlier 10-second version, check normalized Decay automation. A 100% point now gives 15 seconds.

## Choosing a space

| Model | Starting point | Listen for |
| --- | --- | --- |
| Plate | Drums or lead vocals, 1.8 s Decay, 18 ms Pre-Delay, 88% Diffusion, 28% Damping | A tight cluster of bright reflections behind the initial hit |
| Vintage | Electric keys, 2.8 s Decay, 26 ms Pre-Delay, 46% Mod Depth at 0.51 Hz | A warmer tail with more movement between sustained notes |
| Modern | Picked strings, 3.6 s Decay, 42 ms Pre-Delay, 91% Diffusion, 28% Mod Depth at 0.24 Hz | A clear attack followed by a wide, even decay |

To shape the onset, move **Early / Late** toward Early and turn **Diffusion** down until you hear distinct reflections. Raise Diffusion to blend them, then bring Late back in for sustain. Use **Damping** to shorten the treble decay and soften the first reflections. **High Cut** adjusts brightness across the entire return.

## Signal path

Pre-delay feeds two banks of early reflections per ear. One carries discrete arrivals and the other carries a cluster from four short all-pass stages. Three more all-pass stages on each channel disperse the signal feeding the tail. Complementary sums and differences feed 16 delay lines so changing Diffusion avoids cancelling the same frequencies across the entire network.

Each line has its own decay gain based on its travel time. A normalized Hadamard transform scatters the feedback, and slowly varying rotations redistribute the energy between pairs of lines. Eight output taps move at two rates per tap. Eight remain fixed for pitch stability. Fractional-delay interpolation happens only on the moving outputs, so its treble loss cannot accumulate over repeated trips through the network. Setting **Mod Depth** to zero stops both kinds of motion.

**Low Cut** and **High Cut** apply third-order Butterworth filters to the wet return after the network. The dry path stays unfiltered. Each filter is down 3 dB at its cutoff and rolls off at a nominal 18 dB per octave. The treble slope steepens near half the sample rate. If the cutoffs overlap, both filters still apply. All sessions now use these cuts. Saved frequencies and automation carry over from the shelving version, so existing mixes can lose more bass and treble in the reverb.

**Early / Late** isolates reflections at 0% and the diffuse tail at 100%. At 50% both retain the model's original levels. **Bass Decay** sets the low-frequency decay to 50–150% of the main time, with a transition set by **Bass Crossover** between 80 and 800 Hz. At maximum extension the nominal bass decay is 22.5 seconds. The plugin reports a conservative 35-second tail to hosts to allow space for the sound to fade.

**Width** scales the wet side signal, and stereo-linked **Ducking** leaves space for the dry attack.

Delay storage is allocated during preparation. The audio thread reads parameters at block boundaries, ramps continuous changes and crossfades read heads for geometry and pre-delay changes. The North Star, wordmark and model icons live in `Source/Artwork.h`. The dial texture is rendered once per editor in `Source/CustomLookAndFeel.cpp`.

## Build and test

Use CMake 3.22 or newer and a C++17 compiler. CMake fetches JUCE 7.0.9. To use an existing checkout, add `-DFETCHCONTENT_SOURCE_DIR_JUCE=/path/to/JUCE` to the configure command. Linux needs pkg-config, ALSA, FreeType, X11, Xext, Xrandr, Xinerama and Xcursor development packages.

The existing build copies the VST3 to the user plugin directory. On Linux, use a temporary HOME during configuration to isolate test builds from installed versions.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DSIRENX_BUILD_TESTS=ON
cmake --build build --config Release --target SirenX_Standalone SirenX_VST3 SirenXTests
ctest --test-dir build -C Release --output-on-failure
```

Find the standalone and plugin under `build/SirenX_artefacts/Release`. On macOS, build the additional `SirenX_AU` target. The nine headless tests cover dry and bypass routing, impulse timing, wet filter isolation, control response, ducking, automation, project recall, graph geometry, spectrum smoothing and extended tails. Run `ctest --test-dir build -C Release -R SirenX.acoustics -V` for the per-model echo density, stereo and high-frequency decay checks.
