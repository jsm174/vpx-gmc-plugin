# VPX GMC plugin

A [Visual Pinball X](https://github.com/vpinball/vpinball) plugin that runs a
table's Godot media controller (GMC) inside VPX.

GMC is the Godot add-on that [MPF](https://missionpinball.org) and
[GLF](https://github.com/mpcarr/vpx-glf) tables use for their backbox and LCD
screens: slides, videos, sounds and scores.

## Why

Without this plugin a table's GMC is a separate Godot program, exported for
each operating system, that the table starts next to VPX. With it:

- there is no second program and no extra window: Godot runs inside VPX
- one pack file (`.pck`) replaces the program exported for each system
- the GMC screen is a VPX display, shown on the backglass, the ScoreView or
  the playfield like a DMD
- GMC's sound goes through VPX's mixer

## Install

Download the archive for your system from the
[releases](https://github.com/vpinball/vpx-gmc-plugin/releases) and put its
`gmc` folder in VPX's `plugins` folder:

| | |
|---|---|
| macOS | `~/Library/Application Support/VPinballX/10.9/plugins/gmc` |
| Linux | `~/.local/share/VPinballX/10.9/plugins/gmc` |
| Windows | `%AppData%\VPinballX\10.9\plugins\gmc` |

Then enable it in `VPinballX.ini`, in the folder above `plugins`:

```ini
[Plugin.GMC]
Enable = 1
```

### Settings

| Setting | | Default |
|---|---|---|
| `[Plugin.GMC] Enable` | turns the plugin on | `0` |
| `[Plugin.GMC] FrameRate` | Godot frames per second, 10 to 120 | `30` |
| `[ScoreView] Priority.GMC` | draws the GMC screen on the ScoreView window ahead of other renderers | |

### iOS and Android

VPX cannot load plugins on mobile, so there the plugin is compiled into VPX.
Build this plugin for the platform (see [Building](#building)), then build VPX
with one more option that points at the resulting `gmc` folder:

```sh
cmake -DPLATFORM=android -DARCH=arm64-v8a -DCMAKE_BUILD_TYPE=Release \
      -DVPX_EXTRA_STATIC_PLUGIN_DIRS=/path/to/gmc -B build/android-arm64-v8a
```

The same option works with `-DPLATFORM=ios -DARCH=arm64`. The Gradle and
Xcode steps after it are unchanged, and the settings are the same as on
desktop. It needs VPX at
[`4ae9a466e`](https://github.com/vpinball/vpinball/commit/4ae9a466e) or later.

## Using it in a table

1. Export the table's GMC project as a pack with the Godot 4.8 editor:

   ```sh
   godot --headless --path MyTable-gmcdisplay --import
   godot --headless --path MyTable-gmcdisplay --export-pack "<preset>" mytable_gmc.pck
   ```

2. Put the pack next to the table. Its name is the one the table gives its
   media controller, with `.pck`.
3. The table creates `GMC.Controller` as its media controller:
   `CreatePluginObject("GMC.Controller")`. It has the members GLF expects, so a
   GLF table only changes that name.

A table without GLF can ask the plugin for mpcarr's BCP client:
`controller.LoadBcpScript`, then `CreateVpxBcpController()`.

## Technical notes

- **Godot is a library here.** The plugin loads `libgodot` (LibGodot), starts
  the pack on a thread of its own, and talks to GMC over BCP on a loopback
  connection, as MPF does.
- **`libgodot` is a patched Godot, not a stock one.** It is Godot 4.8-stable
  with 12 patches: nine are Migeran's pull requests that Godot has not all
  merged yet, three are this plugin's. The Godot project has not reviewed or
  endorsed this build, so report problems here, not to Godot.
  [docs/godot-patches.md](docs/godot-patches.md) lists each patch and its
  status.
- **A Godot instance per game.** It is created when the table starts its media
  controller and destroyed when the game ends, so nothing of one table stays
  behind for the next.
- **The log line.** When VPX loads the plugin it writes its version, commit and
  Godot to `vpinball.log`. Quote it when reporting a problem:
  `GMC plugin v0.5.0 (1a2b3c4) loaded, with Godot 4.8-stable and 12 patches`

## Building

```sh
BUILD_TYPE=Release ./platforms/macos-arm64/external.sh
cmake -DPLATFORM=macos -DARCH=arm64 -DCMAKE_BUILD_TYPE=Release -B build/Release
cmake --build build/Release
```

`external.sh` fetches VPX's plugin headers and builds the patched Godot, which
takes a while the first time and needs SCons and Python's `zstandard`. The
result is the `gmc` folder in the build folder. The other platforms have their
own script in `platforms/`: `linux-x64`, `linux-aarch64`, `windows-x64`,
`ios-arm64` and `android-arm64-v8a` (which needs `ANDROID_NDK_ROOT`, NDK 29).

Versions are listed in [CHANGELOG.md](CHANGELOG.md). The version itself is
only in `src/GMCVersion.h`.

Every push to `master` replaces the `latest` pre-release. To release a version,
edit that release on GitHub: change its tag to `v<version>`, give it a title
and untick *pre-release*. Its archives already carry the version and commit.
The next push makes a new `latest`.

## Credits

Derived from mpcarr's [vpx-bcp-controller](https://github.com/mpcarr/vpx-bcp-controller),
the BCP media controller for VPX, whose scripting object and BCP handling this
plugin follows. It builds on [GLF](https://github.com/mpcarr/vpx-glf),
[GMC](https://github.com/missionpinball/mpf-gmc) and BCP from the Mission
Pinball Framework, LibGodot and its reinitialization patches by Migeran, and
was built and tested with [Dark Chaos](https://github.com/apophis79/darkchaos)
by apophis.
