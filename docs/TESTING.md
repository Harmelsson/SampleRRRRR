# How to install and test the plugins (Windows + FL Studio)

## 1. Download a build
Every plugin is its own download. You only ever fetch the plugin you want.

1. Open https://github.com/Harmelsson/samplerrrrr/releases/latest
   (or: the repo's front page → the **Releases** box on the right → the one marked **Latest**).
2. The page lists one zip per plugin (`Seed-Windows.zip`, `Sane-Windows.zip`, `SampleRRRRR-Windows.zip`, `Strand-Windows.zip`, `Beef-Windows.zip`, `Vortex-Windows.zip`, `Nebula-Windows.zip`, ...)
   and a small table saying which build each one is. Click the zip of the plugin you want.
3. Unzip it. Inside: `VST3/` (the plugin), `Standalone/` (the same plugin as a normal app, if it has one),
   and `BUILD.txt` (which version and build this is).

A zip is only replaced when that plugin (or code it shares with others) changed, and only once its
build has fully succeeded (compiled + all tests passed). Older builds stay available as releases
named `<Plugin>-build-N`.
To see a build that's still running: the **Actions** tab at the top of the repo page
(yellow dot = running, green ✓ = done, red ✗ = failed — the agent fixes red ones).

## 2. Install into FL Studio
1. **Close FL Studio** (Windows locks plugin files that are in use).
2. Copy everything inside `VST3/` (e.g. the `Seed.vst3` folder) to
   `C:\Program Files\Common Files\VST3\` (Windows asks for admin permission — allow it).
   Replacing an older version: overwrite it.
3. Start FL Studio. First time only: **Options → Manage plugins → Find installed plugins**.
   Seed, Sane, Strand, Beef, Vortex, Ripple and Nebula appear under the manufacturer **Partial**, SampleRRRRR under **Harmelsson**.
4. Add it: Channel rack → **+** → search "Seed" (or "Sane", the drum plugin, "Strand", the overtone sampler, "Ripple", the water-bowl synth, or "Nebula", the spiral sampler). SampleRRRRR, Beef (the sample beefer) and Vortex (the circular frequency field) are effects:
   add them to a mixer insert.

Check the tiny grey text in the bottom-right of the plugin window: `v0.1.0 · build N · abc1234`.
**N must match the build number in `BUILD.txt`** — otherwise FL is still using an old copy.
(SampleRRRRR shows it since v0.2.0, bottom right.)

Every plugin has a manual explaining each control: `plugins/<Name>/MANUAL.md` in the repository.

## 3. Quick try without FL (optional)
`Standalone/Seed.exe` runs Seed as its own app (pick your audio device in its Options menu).
The **Drone** switch makes sound without any keyboard.

## 4. Reporting back
Anything is useful, in any form: what you did → what you heard/saw → what you expected or wished.
Screen recordings with sound are gold. Mention the build number.

## Safety
Every plugin has a built-in limiter at −1 dBFS that can't be switched off, but **start with your
speaker/headphone volume low** on a new build anyway.
