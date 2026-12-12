# Trying Dark Chaos with the GMC plugin

Dark Chaos (by apophis) is a GLF table whose LCD/backbox display is a Godot
project (GMC, the Godot media controller). Normally GLF starts that project as a
separate `darkchaos_gmc.exe`. With this plugin there is no executable: the
project is exported once as a Godot pack (`darkchaos_gmc.pck`), and the plugin
runs it inside VPX, offscreen, and shows it on the backglass art (through a B2S
display overlay) and in VPX's ScoreView window (which B2S or PUP can embed).

This guide goes from nothing to playing:

1. [Install the plugin](#1-install-the-plugin)
2. [Get the table](#2-get-the-table)
3. [Get Godot](#3-get-godot)
4. [Build the table folder](#4-build-the-table-folder)
5. [Play](#5-play)

> [!WARNING]
> This is an experiment, not an official Visual Pinball project, and Dark Chaos
> 3.0 is a work in progress in its author's repository. Do not report problems
> with this setup to the Visual Pinball team or to the table author.

## What you need

| | |
|---|---|
| VPX | a 10.9 build recent enough for the plugin (the plugin is built against the VPX revision pinned in `platforms/config.sh`) |
| Godot editor | **4.8** exactly, the version the plugin's `libgodot` is built from. A pack exported by another version may not load |
| `git` | to clone the table repository (about 2.6 GB) |
| Python 3 | for the table build script |
| [vpxtool](https://github.com/francisdb/vpxtool) | assembles the `.vpx` from the repository's extracted table, must be on `PATH` |
| This repository | for `tools/darkchaos_table.py` (clone it, or download that one file) |

## 1. Install the plugin

Download the archive for your platform from this repository's
[latest release](https://github.com/jsm174/vpx-gmc-plugin/releases/tag/latest)
(`vpx-gmc-plugin-<platform>-<arch>`), or build it as described in the
[README](../README.md#build). It holds one folder, `gmc`, with `plugin.cfg`,
the plugin library and `libgodot`.

Copy the `gmc` folder into one of VPX's plugin folders. The per-user one keeps
it apart from VPX's own plugins (create `plugins` if it does not exist):

| Platform | Per-user plugin folder |
|---|---|
| macOS | `~/Library/Application Support/VPinballX/10.9/plugins/` |
| Windows | `%APPDATA%\VPinballX\10.9\plugins\` |
| Linux | `~/.local/share/VPinballX/10.9/plugins/` |

VPX also loads plugins from its own folder: `plugins/` next to the VPX
executable, or `VPinballX_BGFX.app/Contents/PlugIns/` on macOS.

Then enable it in `VPinballX.ini` (in the folder above the `plugins` folder),
or in VPX's in-game plugin settings:

```ini
[Plugin.GMC]
Enable = 1
```

The B2S plugin must be enabled too, for the backglass. Optionally, the plugin
can also draw the display on the ScoreView window:

```ini
[ScoreView]
; 1 = floating window, 2 = embedded in the playfield window
ScoreViewOutput = 2
; draw the GMC display on the ScoreView before other renderers (B2S, PUP, Nixie...)
Priority.GMC = 10
```


## 2. Get the table

Dark Chaos 3.0 has no packaged release yet. Its repository holds the table
extracted into text files, the GLF scripts and the Godot project:

```sh
git clone https://github.com/apophis79/darkchaos.git
```

| In the clone | |
|---|---|
| `DarkChaos-Dev/` | the table, extracted (vpxtool layout) |
| `scripts/src/` | the table script, split into many `.vbs` files (GLF included) |
| `godot/DarkChaos-Dev-gmcdisplay/` | the GMC Godot project, the backbox/LCD |
| `Dark Chaos (Apophis 2025) v3.0 *.directb2s` | backglasses |

## 3. Get Godot

Download the **Godot 4.8 stable** editor for your computer from
[godotengine.org](https://godotengine.org/download/archive/) (the standard
build, not .NET). Export templates are not needed. The build script runs it
from the command line:

| Platform | Editor executable |
|---|---|
| macOS | `Godot.app/Contents/MacOS/Godot` |
| Windows | `Godot_v4.8-stable_win64_console.exe` (the console one, so the export prints its progress) |
| Linux | `Godot_v4.8-stable_linux.x86_64` |

## 4. Build the table folder

```sh
python3 tools/darkchaos_table.py path/to/darkchaos "path/to/tables/Dark Chaos" --godot path/to/godot-editor
```

This takes a few minutes (Godot imports about 900 MB of assets the first time)
and produces:

```
Dark Chaos/
  Dark Chaos 3.0.vpx          the table
  Dark Chaos 3.0.directb2s    the 2-screen backglass, with the GMC display on its screen area
  darkchaos_gmc.pck           the Godot project, run by the plugin (about 830 MB)
```

What the script does:

- **Table script.** The repository's table only loads its script at runtime
  from `scripts\dest\vpx\tablescript.vbs`, which its author builds with Grunt.
  The script concatenates the same files in the same order and puts them into
  the table, so the `.vpx` stands on its own.
- **GMC controller.** GLF creates its media controller as `BCP.Controller`
  (mpcarr's plugin, which starts the `.exe`). The script changes that one
  call to `GMC.Controller`, this plugin. GLF's debug monitor keeps
  `BCP.Controller`.
- **GLF production mode.** It sets `glf_production_mode = True`. In development
  mode GLF would start the author's own Godot installation from Windows paths;
  in production mode it asks for `darkchaos_gmc`, which the plugin resolves to
  `darkchaos_gmc.pck` next to the table.
- **Assembles** the `.vpx` with vpxtool and copies the 2-screen backglass,
  adding a B2S display overlay that shows the GMC display on the big screen
  area of the art (see [The backglass](#the-backglass)).
- **Exports the pack.** It adds an export preset named `VPX GMC Plugin` to
  the Godot project (in your clone) and runs
  `godot --headless --import` then `godot --headless --export-pack`. The pack
  holds textures in both desktop (S3TC/BPTC) and mobile (ETC2/ASTC) formats.

Already have a pack? Use `--pck path/to/darkchaos_gmc.pck` instead of `--godot`.
The pack must be named `darkchaos_gmc.pck` next to the table: the name comes
from the table's game name (`cGameName = "darkchaos"`) plus `_gmc`, matched
without regard to case.

To export the pack by hand instead, in the Godot editor open
`godot/DarkChaos-Dev-gmcdisplay`, then *Project > Export*, add any desktop
preset (it needs no templates for a pack), and use *Export PCK/ZIP* to save
`darkchaos_gmc.pck`.

## 5. Play

Open `Dark Chaos 3.0.vpx` in VPX and play. After a second or two (the plugin
starts Godot when GLF connects) the Dark Chaos display appears in the screen
area of the backglass (and in the ScoreView, if you gave it `Priority.GMC`),
starting with its attract mode. GMC's music and callouts play through VPX's
mixer, on the backglass sound device, as the `GMC` audio source.

In the table's options (F12 or the in-game menu), *Glf Backbox Control
Protocol* must stay *On*, its default.

The VPX log (`vpinball.log` in the preferences folder) shows the plugin's side:

```
GMC plugin v0.1.0 loaded
Display DefaultDisplay 1280x720 published as ctrl://gmc/display?id=0
Starting Godot in process with .../darkchaos_gmc.pck
Godot started in 1025 ms
```

and, when the game ends, `Godot destroyed in ... ms`: each game gets a new
Godot instance, so the next table (Godot or not) starts clean.

## The backglass

The 2-screen backglass art has an empty screen area (at 148,155, 1630x917 in
its 1920x1488 image). B2S can draw VPX displays on its art with *display
overlays*, kept in the `.directb2s` as a `<Displays>` element. The build script
adds one there for the GMC display:

```xml
<Displays><DMD Target="Backglass" Source="ctrl://gmc/display?id=0" X="148" Y="155" W="1630" H="917" Style="LCD" /></Displays>
```

The same overlay is in [`tools/darkchaos-backglass.nix`](../tools/darkchaos-backglass.nix),
a Nixie layout file. To add it to another copy of the backglass, open the B2S
plugin's *Edit "<backglass file name>"* page in VPX's in-game plugin settings,
choose *Import from a Nixie layout file*, pick that file and *Import displays*;
B2S saves it into the `.directb2s`. The same page can move or resize it.

So the display can be shown three ways, together or not:

| Where | How |
|---|---|
| Backglass, on the art | B2S display overlay (above), the backglass renderer stays B2S |
| ScoreView window | `Priority.GMC` in `[ScoreView]`; B2S or PUP can embed the ScoreView |
| A flasher | *Display* mode, image source link `ctrl://gmc/display?id=0` |

## When it does not work

| Symptom | |
|---|---|
| No GMC display anywhere, log has no `Starting Godot` | the plugin is not enabled, or GLF is not in production mode (rebuild with the script), or the table option *Glf Backbox Control Protocol* is off |
| Backglass art shows, but its screen area stays dark | the backglass is not the one built by the script (no `<Displays>` overlay), or the B2S plugin is disabled |
| `No Godot pack found for darkchaos_gmc` | the pack is not next to the table, or not named `darkchaos_gmc.pck` |
| `Godot started` but the ScoreView shows something else | another renderer has priority: raise `Priority.GMC` in `[ScoreView]` |
| Godot errors about the pack or resources | the pack was exported by another Godot version than 4.8 |
| `Can not start VPX BCP Controller` message box | the plugin did not load (check the log for `Plugin GMC loaded`), or the table still creates `BCP.Controller` (rebuild it with the script) |
