# Godot patches

`libgodot` is Godot 4.8-stable built with the 12 patches in
[`platforms/patches/godot`](platforms/patches/godot). The Godot project has
not reviewed or endorsed this build. Report problems with it to this
repository, not to Godot or Migeran.

Status on 2026-12-19:

| Patch | What it does | Source | Status in Godot |
|---|---|---|---|
| `0001` | Refreshes cached project settings after a restart | [#123552](https://github.com/godotengine/godot/pull/123552) | Merged for 4.9, not in 4.8 |
| `0002` | Resets singleton pointers | [#123999](https://github.com/godotengine/godot/pull/123999) | Open, approved |
| `0003` | Resets global registries | [#124000](https://github.com/godotengine/godot/pull/124000) | Open, not reviewed |
| `0004` | Cleans up GDScript state | [#124001](https://github.com/godotengine/godot/pull/124001) | Open, approved |
| `0005` | Cleans up rendering state | [#124003](https://github.com/godotengine/godot/pull/124003) | Open, not reviewed |
| `0006` | Cleans up the desktop platform instances | [#124004](https://github.com/godotengine/godot/pull/124004) | Open, not reviewed |
| `0007` | Fixes EGL cleanup | [#124005](https://github.com/godotengine/godot/pull/124005) | Open, not reviewed |
| `0008` | Restores the working directory after shutdown | [#124006](https://github.com/godotengine/godot/pull/124006) | Open, not reviewed |
| `0009` | Lets classes and StringNames be set up again | [#123720](https://github.com/godotengine/godot/pull/123720) | Open, not reviewed |
| `0010` | Offscreen display server (no window) and audio pulled by the host | this plugin | Not submitted |
| `0011` | LibGodot entry point for iOS | this plugin | Not submitted |
| `0012` | LibGodot entry point for Android without Godot's Java library, and a static library build | this plugin | Not submitted |

- **`0001` to `0009` are Migeran's work, not this project's.** They are the
  reinitialization pull requests opened by Gergely Kis of
  [Migeran](https://migeran.com), written by Gábor Koncz and sponsored by
  Xibbon Inc. They let a LibGodot instance be destroyed and created again in
  one process, which the plugin does for every game because VPX's frontend
  keeps one process alive across tables. They are applied as their pull
  requests have them, except one hunk of `0009` adapted by hand to 4.8.
- **Eight of the nine are not accepted by Godot.** They were written for
  Godot's `master`, can change before they are merged, and may never be.
  Applying them to 4.8 is this project's decision.
- **`0010` to `0012` exist because stock Godot cannot do what the plugin
  needs:** render without a window, hand its audio to a host, or start as a
  library on iOS and Android.
- **A patch is dropped** when the Godot release this plugin builds from
  contains it. The steps are below.

Godot and these patches are MIT licensed. Godot's license and third-party
notices are in the plugin folder's `licenses` directory.

## Updating the patches

To move to a new Godot release, or to refresh the patches:

1. Check each pull request in the table above
   and drop the patches the new release contains.
2. Fetch the others again (`gh pr diff <number> -R godotengine/godot --patch`)
   and apply them to the new tag, then `0010` to `0012`.
3. Export the series with
   `git format-patch <tag>..HEAD -o platforms/patches/godot`.
4. Update the table and its date.
