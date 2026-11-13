# VST Factory

VST3 plugins for FL Studio on Windows (they should load in other DAWs too), all built from this one repository.

## Download a plugin

Each plugin is its own download. Go to the **[latest release](../../releases/latest)** and pick the zip of the plugin you want:

| Plugin | What it is | File |
|---|---|---|
| **Seed** | Stretched-partial additive synth with a tuning calculator | `Seed-Windows.zip` |
| **Sane** | Feedback-synthesis drums | `Sane-Windows.zip` |
| **SampleRRRRR** | Always-recording sampler effect: drag the last few bars into the playlist | `SampleRRRRR-Windows.zip` |

A zip is only rebuilt when that plugin changed, and the release page shows which build each one is. Install steps are in [docs/TESTING.md](docs/TESTING.md) (also inside every zip as `HOW_TO_INSTALL.md`).

## Layout

- `plugins/<Name>/` – one folder per plugin (source, tests, its own README).
- `shared/` – code the plugins share (tuning maths, safety limiter, UI parts).
- `docs/` – status, log, lessons, ideas, install guide.
- `.github/` – the automatic Windows build that publishes one zip per changed plugin.

Agents working here: read [CLAUDE.md](CLAUDE.md) first.

## Building from source

Requires CMake 3.22+ and a C++20 compiler (Visual Studio 2022 on Windows). JUCE is downloaded automatically.

```
cmake -B build                      # add -DFACTORY_PLUGINS=Seed to build just one plugin
cmake --build build --config Release
```
