# VPX GMC plugin

> [!WARNING]
> **This is not an official Visual Pinball project.** It is a personal
> experiment. It is not part of Visual Pinball X, not supported by the VPX
> team, and may change or disappear at any time. Use it at your own risk.

Runs a Godot media controller (GMC, the Godot add-on that MPF and GLF tables
use for their backbox and LCD) inside the VPX process. Godot 4.6 and later
can be built as a library (LibGodot), so no Godot executable is launched:

- the plugin loads `libgodot` and starts the table's exported Godot pack (`.pck`)
  in process, on its own thread, with no window of any kind: a small Godot
  patch adds an `offscreen` display server that renders into textures only
- the table talks to GMC over BCP (Backbox Control Protocol) exactly as before,
  through a loopback connection the plugin makes to GMC's own BCP server
- the frames GMC sends for its DMD/LCD output are published as a VPX display
  (`ctrl://gmc/display?id=N`), which B2S display overlays put on the backglass
  art and flashers on the playfield, and the plugin can draw them on VPX's
  ScoreView window (which B2S or PUP can embed)
- GMC's sounds go to VPX's mixer as a plugin audio source, like other plugins

```
 VPX process
 ┌───────────────────────────────────────────────────────────────────┐
 │ table script (GLF)                                                │
 │   CreatePluginObject("GMC.Controller")                            │
 │        │                                                          │
 │ plugin-gmc ── starts once ──▶ Godot thread: libgodot + game pack  │
 │        │                      offscreen, no window; GMC: slides,  │
 │        │◀──── BCP over ──────▶ widgets, sounds, MPFDMDDisplay     │
 │        │      127.0.0.1                                           │
 │        ▼                                                          │
 │ VPX display ctrl://gmc/display?id=0 ◀── rgb_dmd_frame             │
 │   ├─▶ B2S display overlay on the backglass art                    │
 │   ├─▶ ScoreView window (Priority.GMC), B2S or PUP can embed it    │
 │   └─▶ flashers in Display mode                                    │
 └───────────────────────────────────────────────────────────────────┘
```

## Table side

The plugin provides the scripting object `GMC.Controller`
(`CreatePluginObject("GMC.Controller")`). It has the members GLF expects from a
BCP media controller (those of mpcarr's
[vpx-bcp-controller](https://github.com/mpcarr/vpx-bcp-controller)), so a GLF
table only changes the name it creates. The plugin does not take the
`BCP.Controller` names, so both plugins can be installed side by side.

| Member | |
|---|---|
| `ConnectToBuild(port, executable)`, `Connect(port, executable)` | start the pack named like `executable` in process, then connect to it |
| `Connect(port, godot, projectFolder)` | start an imported Godot project folder in process (`--path`), then connect; `godot` is ignored |
| `ConnectToDebug(port)` | connect to a media controller that already runs, nothing is started |
| `Send(line)` | send one BCP command |
| `ReadMessage()` | next message from the media controller, or `Nothing`; it has `Command`, `GetValue(key)` and `RawMessage` |
| `RegisterDisplay(name, width, height, id, isDmd)` | publish the GMC display `name` as `ctrl://gmc/display?id=id` |
| `ClearDisplays()`, `Disconnect()`, `EnableLogging()`, `Connected`, `LastError` | |

No executable is ever run. `executable` only names the pack: the plugin looks
next to the table for the same name with a `.pck` extension, ignoring case and
any `.exe`, `.app`, `.x86_64`, `.arm64` or `.lnk` extension. A table that
connects with `CGameName & "_gmc"` and a `darkchaos_gmc.pck` next to it is all
it takes.

What a GLF table needs:

1. Export the GMC project as a pack (once per Godot version, any platform's
   Godot editor works, no export templates are needed):
   ```sh
   godot --headless --path godot/MyTable-gmcdisplay --import
   godot --headless --path godot/MyTable-gmcdisplay --export-pack "<preset>" mytable_gmc.pck
   ```
   `<preset>` is an export preset of the project, for any desktop platform.
   The pack must be built by the same Godot minor version as the plugin's
   `libgodot` (4.8). The project must use the Forward+ or Mobile renderer.
2. Put `mytable_gmc.pck` next to the `.vpx`.
3. GLF's media controller (`GlfVpxBcpController` in `glf.vbs`) creates
   `GMC.Controller` instead of `BCP.Controller`, and GLF is in production mode
   (`glf_production_mode = True`) so that it calls `ConnectToBuild`. GLF's debug
   monitor (`GlfMonitorBcpController`) is not a GMC and keeps `BCP.Controller`.

The display needs nothing in the table. The plugin draws it on the ScoreView
window, like Nixie, when its renderer has priority there (`Priority.GMC` in
`[ScoreView]`); B2S and PUP can embed the ScoreView. It is not offered for the
backglass, where it would replace the B2S art. The display is also published as
`ctrl://gmc/display?id=N` (GLF's `RegisterDisplay` id): a B2S display overlay
shows it on the backglass art, and a flasher in *Display* mode on the playfield.

[docs/dark-chaos.md](docs/dark-chaos.md) walks through all of it with Dark
Chaos, from the repositories to playing.

## Settings

```ini
[Plugin.GMC]
Enable = 1
; FrameRate = 30   ; Godot frames per second, 10 to 120

[ScoreView]
; draw the GMC display on this window before other renderers
Priority.GMC = 10
```

## Build

```sh
BUILD_TYPE=Release ./platforms/macos-arm64/external.sh
cmake -DPLATFORM=macos -DARCH=arm64 -DCMAKE_BUILD_TYPE=Release -B build/Release
cmake --build build/Release -- -j$(sysctl -n hw.ncpu)
mkdir -p ~/Library/Application\ Support/VPinballX/10.9/plugins
cp -a build/Release/gmc ~/Library/Application\ Support/VPinballX/10.9/plugins/
```

`external.sh` copies the VPX plugin SDK headers (pinned by `VPINBALL_SHA`, or
`VPINBALL_SOURCE_DIR`), then clones Godot at `GODOT_TAG` and builds it as a
shared library (or uses `GODOT_SOURCE_DIR`). It needs SCons and Python's
`zstandard` module (`pip install scons zstandard`). It applies the patches in
`platforms/patches/godot` (to a local `GODOT_SOURCE_DIR` too, unless they are
already applied). The build output and a cache marker go to
`third-party/runtime-libs/<platform>-<arch>`, so Godot is only rebuilt when its
tag, the patches or the options change.

| Platform | Script | CMake | Godot options |
|---|---|---|---|
| macOS arm64 | `platforms/macos-arm64` | `-DPLATFORM=macos -DARCH=arm64` | Metal |
| macOS x64 | `platforms/macos-x64` | `-DPLATFORM=macos -DARCH=x64` | Vulkan through MoltenVK (Godot has no Metal on Intel); the script installs the Vulkan SDK with Godot's `install_vulkan_sdk_macos.sh` |
| Linux x64 / aarch64 | `platforms/linux-x64`, `platforms/linux-aarch64` | `-DPLATFORM=linux -DARCH=x64` / `aarch64` | Vulkan |
| Windows x64 / x86 | `platforms/windows-x64`, `platforms/windows-x86` | `-DPLATFORM=windows -DARCH=x64 -G "Visual Studio 18 2026" -A x64` / `-A Win32` | Vulkan (no D3D12) |

The offscreen display server needs a RenderingDevice driver (Metal or Vulkan),
so packs must use the Forward+ or Mobile renderer, not Compatibility.

All platforms build Godot with:

```
scons target=template_release library_type=shared_library debug_symbols=no \
      disable_path_overrides=no sdl=no accesskit=no
```

- `disable_path_overrides=no`: release templates refuse `--main-pack` and
  `--path` otherwise
- `sdl=no`: Godot's joypad driver links its own SDL3, whose Objective-C classes
  clash with the SDL3 VPX already has in the process
- `gdextension_interface.h` is copied from the same Godot tree, so the plugin
  always matches the library

The staged folder holds `plugin.cfg`, `plugin-gmc.dylib` and `libgodot.dylib`
(about 60 MB).

`build/Release/host_test` runs a pack without VPX, which is the quickest check
of a new Godot version or pack:

```sh
build/Release/host_test third-party/runtime-libs/macos-arm64/libgodot.dylib mytable_gmc.pck 1280 720 20 frame.ppm
```

`host_test ... recreate N` destroys and creates Godot N times in one process,
as the plugin does once per game, and prints the time and memory of each cycle.

### Godot patches

Godot is built from the `GODOT_TAG` release (4.8-stable) with the patches in
`platforms/patches/godot`, applied in order by `external.sh`:

| Patch | What it does | Source |
|---|---|---|
| `0001` | Resets cached project settings on reinitialization | [godotengine/godot#123552](https://github.com/godotengine/godot/pull/123552) |
| `0002` | Resets singleton pointers on reinitialization | [godotengine/godot#123999](https://github.com/godotengine/godot/pull/123999) |
| `0003` | Resets global registries | [godotengine/godot#124000](https://github.com/godotengine/godot/pull/124000) |
| `0004` | Cleans up GDScript state | [godotengine/godot#124001](https://github.com/godotengine/godot/pull/124001) |
| `0005` | Cleans up rendering state | [godotengine/godot#124003](https://github.com/godotengine/godot/pull/124003) |
| `0006` | Cleans up the desktop platform instances | [godotengine/godot#124004](https://github.com/godotengine/godot/pull/124004) |
| `0007` | Fixes EGL cleanup | [godotengine/godot#124005](https://github.com/godotengine/godot/pull/124005) |
| `0008` | Restores the working directory after shutdown | [godotengine/godot#124006](https://github.com/godotengine/godot/pull/124006) |
| `0009` | Lets classes and StringNames be set up again | [godotengine/godot#123720](https://github.com/godotengine/godot/pull/123720) |
| `0010` | The offscreen display server and host audio (this plugin's own) | this repository |

`0001` to `0009` are Migeran's LibGodot reinitialization pull requests, which
let a LibGodot instance be destroyed and created again in the same process.
They were still open when this was written; the set's first part,
[#123717](https://github.com/godotengine/godot/pull/123717), is merged and
already in 4.8-stable, and
[#124002](https://github.com/godotengine/godot/pull/124002) (macOS window
delegates) was closed and is not needed without a window. Their branches are
also on [migeran/godot](https://github.com/migeran/godot)
(`migeran_libgodot_master_reinit_*`). They target Godot's master, so they were
applied to 4.8-stable with one conflict, in `0009`: 4.8 guards class setup with
a `SafeFlag` rather than a `bool`, which the patch keeps.

`0010` adds:

- `DisplayServerOffscreen` (`servers/display/display_server_offscreen.*`),
  registered as `offscreen` in each platform's `libgodot_<platform>` file, and
  `screen_prepare_for_drawing` returning quietly without a swap chain
- on macOS, Godot's headless OS layer instead of the `NSApp` one when started
  with `--display-driver offscreen`
- `libgodot_use_host_audio` and `libgodot_mix_audio` (`core/extension/libgodot.h`,
  `godot_instance.cpp`), and `AudioDriverDummy::is_active`

To move to a new Godot release, drop the pull requests it already contains,
refresh the others (`gh pr diff <number> -R godotengine/godot --patch`), apply
them and `0010` to the new tag, then export the series again with
`git format-patch <tag>..HEAD -o platforms/patches/godot`. Once Godot ships
reinitialization itself, only `0010` remains.

## How it runs inside VPX

| File | |
|---|---|
| `src/GMCPlugin.cpp` | plugin load/unload, settings, the Godot thread, created and destroyed per game |
| `src/GodotHost.cpp` | loads `libgodot`, creates the `GodotInstance` through the GDExtension C interface, `start`/`iteration`, the launch arguments |
| `src/Controller.cpp` | the scripting object |
| `src/Bcp.cpp` | BCP client: messages, binary `rgb_dmd_frame` bodies |
| `src/Audio.cpp` | the `Godot` audio source and the thread pulling Godot's mix |
| `src/Displays.cpp` | VPX display sources (triple-buffered) and the ScoreView renderer |

- **Threads.** Godot is created, iterated at `FrameRate` and cleaned up on a
  thread of its own, which Godot then treats as its main thread. With no window
  it needs nothing from VPX's main thread, so GMC's frame cost (about 12 to 15 ms
  for Dark Chaos, mostly reading each DMD frame back from the GPU) and its pauses
  (2.6 s when a game starts) never stall VPX. Godot is started with
  `--max-fps 0` and paced by the thread. Its log lines are queued and written
  from VPX's main thread. GMC's BCP traffic and frames arrive on the plugin's
  socket thread.
- **No window.** Every stock Godot display server opens an OS window, except
  `headless`, which does not render. `platforms/patches/godot` adds
  `DisplayServerOffscreen`: the headless server plus a Metal or Vulkan
  `RenderingDevice` created without any window or swap chain. The main window
  is only a size, viewports render into their render targets, and nothing is
  presented (`screen_prepare_for_drawing` returns quietly without a swap chain).
  LibGodot registers it as `offscreen` and the plugin starts Godot with
  `--display-driver offscreen`. GMC's DMD output reads its viewport back
  itself, so it needs no presented frames.
- **macOS.** LibGodot normally sets Godot up as the owner of `NSApp`
  (delegate, menu, SIGINT handler, main thread). With `--display-driver
  offscreen` the patch uses Godot's headless OS layer instead, which leaves
  VPX's application alone and runs on any thread.
- **Lifetime.** Each game creates a Godot instance and the end of the game
  destroys it, on Godot's thread: GMC comes up at its start screen every time,
  each table can use its own pack, and nothing of the last game (its scene,
  sounds or about 2.5 GB of memory for Dark Chaos, mostly on the GPU) stays
  behind while another table plays. Creating the instance takes about 250 ms.
  At game end the plugin stops pulling audio and closes its BCP client; GMC
  then stops its server and asks to quit, and the instance is destroyed. Stock
  LibGodot can only create one instance per process; Migeran's reinitialization
  pull requests (see [Godot patches](#godot-patches)) clean up Godot's global
  state so it can be set up again.
- **Audio.** Godot runs with its Dummy audio driver, which the patch lets the
  host drive (`libgodot_use_host_audio`, `libgodot_mix_audio`): Godot opens no
  audio device and mixes at VPX's output rate only when asked. A plugin thread
  pulls the mix at the pace of the output and sends it to VPX as the `GMC`
  audio source (backglass target, like WebView), so VPX's devices, volumes and
  the source's gain apply. Leading silence is skipped and a sound ends after
  250 ms of silence. The pump runs only while a game's instance exists.
- **Display buffers.** Each display is triple-buffered between the BCP socket
  thread (writer) and VPX's renderers (readers), with a flag for a frame not yet
  taken, so a reader never goes back to an older frame.

## Known limits

- **Frames go through BCP.** GMC reads its viewport back and sends RGB over the
  loopback socket (2.7 MB per 1280x720 frame). In process, the viewport texture
  could be read directly instead, but GMC does not send frames unless a BCP
  client is connected, so this path needs no change to the pack.
- **Cost.** Godot uses its own thread and the GPU; in game, VPX stayed at
  120 fps on an M1 Max (120 Hz display). GMC's frame rate is its project's
  (Dark Chaos caps itself at 30 fps), whatever `FrameRate` allows.
- **Platforms.** macOS arm64 (Metal) and Linux x64 (Vulkan) have run in VPX.
  The CI workflow (`.github/workflows/build.yml`) builds all six platforms;
  Windows and Intel Macs have not been tried yet. Destroying and creating
  Godot again per game has only run on macOS.

## Credits

This plugin is derived from mpcarr's (flux)
[vpx-bcp-controller](https://github.com/mpcarr/vpx-bcp-controller), the BCP
media controller for VPX: first a C#/.NET COM object, then a native VPX plugin
(`BCP.Controller`, `vpx_bcp_controller.VpxBcpController`) that launches the
table's exported GMC executable and connects to it. From it come:

- the scripting object's members and their behavior (`Connect`,
  `ConnectToBuild`, `ConnectToDebug`, `Send`, `ReadMessage` with `Command`,
  `GetValue` and `RawMessage`, `RegisterDisplay`, `ClearDisplays`,
  `EnableLogging`, `Connected`, `LastError`), so GLF tables work with only the
  name they create changed
- reading messages one at a time with `ReadMessage` (GLF's `BcpDrainMessages`
  adapter), BCP message parsing, the `hello` it sends, and binary bodies read
  by their `bytes=N` length
- publishing GMC's `rgb_dmd_frame` output as VPX displays with
  `RegisterDisplay`, using GMC's own `MPFDMDDisplay`
- naming the media controller by a platform-neutral executable base name
  (`CGameName & "_gmc"`) resolved next to the table, which this plugin uses to
  find the `.pck`

What this plugin adds is running the GMC inside VPX through LibGodot instead
of as a separate executable: the offscreen display server patch, the Godot
thread and lifetime, audio through VPX's mixer and the ScoreView renderer.

It also builds on:

- [GLF](https://github.com/mpcarr/vpx-glf), mpcarr's Game Logic Framework for
  VPX, which speaks BCP from the table script
- [GMC](https://github.com/missionpinball/mpf-gmc), the Godot media controller,
  and BCP, both from the [Mission Pinball Framework](https://missionpinball.org)
  team
- [LibGodot](https://godotengine.org/releases/4.6/), Godot as a library, added
  in Godot 4.6 by Gergely Kis, Gábor Koncz and Ben Rog-Wilhelm (Migeran),
  and Migeran's reinitialization patches (by Gábor Koncz, sponsored by Xibbon)
  that let the plugin destroy and create Godot again for each game
- [Dark Chaos](https://github.com/apophis79/darkchaos) by apophis, the GLF table
  with a GMC display this was built and tested with
