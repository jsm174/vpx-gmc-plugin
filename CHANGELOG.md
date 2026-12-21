# Changelog

Versions follow [Semantic Versioning](https://semver.org). Until 1.0.0, a minor version may change the scripting object
or the plugin's settings.

## 0.5.0

First version published from the Visual Pinball organization.

- Runs a table's Godot media controller (GMC) inside VPX through LibGodot: no Godot executable, no window.
- `GMC.Controller` scripting object with the members GLF expects from a BCP media controller.
- GMC's displays as VPX display sources (`ctrl://gmc/display?id=N`) and on the ScoreView window.
- GMC's audio through VPX's mixer.
- A Godot instance per game, destroyed when the game ends.
- `LoadBcpScript` adds mpcarr's `vpx-bcp.vbs` to the script of a table that does not use GLF.
- Builds for macOS arm64, Linux x64 and aarch64, Windows x64, iOS arm64 and Android arm64-v8a.
- `libgodot` is Godot 4.8-stable with 12 patches, see [docs/godot-patches.md](docs/godot-patches.md).
