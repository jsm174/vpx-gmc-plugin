#!/usr/bin/env python3
# Builds a playable Dark Chaos 3.0 folder for the GMC plugin from a clone of https://github.com/apophis79/darkchaos:
# the .vpx (table script inlined, GLF in production mode, its media controller created as GMC.Controller),
# the directb2s (with a display overlay showing the GMC display on the art), and darkchaos_gmc.pck (exported here with a Godot editor, or copied from --pck).

import argparse
import glob
import os
import re
import shutil
import subprocess
import sys

PRESET_NAME = "VPX GMC Plugin"
PRESET = '''
[preset.{index}]

name="{name}"
platform="macOS"
runnable=false
dedicated_server=false
custom_features=""
export_filter="all_resources"
include_filter="*.cfg"
exclude_filter=""
export_path=""
script_export_mode=2

[preset.{index}.options]

binary_format/architecture="arm64"
texture_format/s3tc_bptc=true
texture_format/etc2_astc=true
'''
SCRIPT_PATTERNS = ["vpx/**/*.vbs", "game/**/*.vbs", "glf/glf.vbs", "glf/shows/*.vbs", "glf/yamlshows/*.vbs"]
TABLE_NAME = "Dark Chaos 3.0"
BACKGLASS_DISPLAY = '<Displays><DMD Target="Backglass" Source="ctrl://gmc/display?id=0" X="148" Y="155" W="1630" H="917" Style="LCD" /></Displays>'

PACK_NAME = "darkchaos_gmc.pck"


def table_script(repo):
    src = os.path.join(repo, "scripts", "src")

    def excluded(path):
        rel = os.path.relpath(path, src).replace(os.sep, "/")
        name = os.path.basename(rel)
        return rel.startswith("unittests/") or name.endswith((".test.vbs", "-mpf.vbs", "-ignore.vbs"))

    def order(path):
        return os.path.relpath(path, src).lower().replace("_", "\x00")

    files = []
    for pattern in SCRIPT_PATTERNS:
        for path in sorted(glob.glob(os.path.join(src, pattern), recursive=True), key=order):
            if not excluded(path) and path not in files:
                files.append(path)
    files.append(os.path.join(repo, "cached-functions.vbs"))

    parts = []
    for path in files:
        with open(path, encoding="utf-8-sig", errors="replace") as f:
            parts.append(f.read())
    script = "\n".join(parts)
    script = "\n".join("" if line.strip().lower() == "option explicit" else line for line in script.split("\n"))
    media = script.index("Class GlfVpxBcpController")
    create = 'CreatePluginObject("BCP.Controller")'
    at = script.index(create, media)
    script = script[:at] + 'CreatePluginObject("GMC.Controller")' + script[at + len(create):]
    production = "Dim glf_production_mode : glf_production_mode = False"
    if production not in script:
        sys.exit("glf_production_mode line not found in the GLF sources")
    return script.replace(production, "Dim glf_production_mode : glf_production_mode = True")


def main_script(repo, tablescript):
    with open(os.path.join(repo, "DarkChaos-Dev", "script.vbs"), encoding="utf-8-sig", errors="replace") as f:
        main = f.read()
    include = 'Include("scripts\\dest\\vpx\\tablescript.vbs")'
    if include not in main:
        sys.exit("include line not found in DarkChaos-Dev/script.vbs")
    declared = {m.group(1).lower() for m in re.finditer(r"(?im)^\s*Dim\s+(\w+)", tablescript)}
    lines = []
    for line in main.split("\n"):
        m = re.match(r"(?i)^\s*Dim\s+(\w+)\s*$", line.rstrip("\r"))
        lines.append("" if m and m.group(1).lower() in declared else line)
    return "\n".join(lines).replace(include, tablescript)


def build_table(repo, out_dir):
    work = os.path.join(out_dir, "extracted")
    shutil.rmtree(work, ignore_errors=True)
    shutil.copytree(os.path.join(repo, "DarkChaos-Dev"), work)
    with open(os.path.join(work, "script.vbs"), "w", encoding="utf-8", newline="\r\n") as f:
        f.write(main_script(repo, table_script(repo)).replace("\r\n", "\n"))

    table = os.path.join(out_dir, TABLE_NAME + ".vpx")
    subprocess.run(["vpxtool", "assemble", "-f", work, table], check=True)
    shutil.rmtree(work)

    b2s = os.path.join(repo, "Dark Chaos (Apophis 2025) v3.0 2scr.directb2s")
    if os.path.exists(b2s):
        add_backglass_display(b2s, os.path.join(out_dir, TABLE_NAME + ".directb2s"))
    return table


# Same result as importing tools/darkchaos-backglass.nix with B2S's display overlay editor: the GMC display on the
# screen area of the backglass art
def add_backglass_display(src, dst):
    with open(src, encoding="utf-8-sig") as f:
        data = f.read()
    if "<Displays>" not in data:
        end = data.rindex("</DirectB2SData>")
        data = data[:end] + "  " + BACKGLASS_DISPLAY + "\n" + data[end:]
    with open(dst, "w", encoding="utf-8") as f:
        f.write(data)


def export_pack(repo, godot, out_dir):
    project = os.path.join(repo, "godot", "DarkChaos-Dev-gmcdisplay")
    presets_path = os.path.join(project, "export_presets.cfg")
    with open(presets_path, encoding="utf-8") as f:
        presets = f.read()
    if f'name="{PRESET_NAME}"' not in presets:
        index = len(re.findall(r"(?m)^\[preset\.\d+\]", presets))
        with open(presets_path, "a", encoding="utf-8") as f:
            f.write(PRESET.format(index=index, name=PRESET_NAME))
    pack = os.path.join(os.path.abspath(out_dir), PACK_NAME)
    subprocess.run([godot, "--headless", "--path", project, "--import"], check=True)
    subprocess.run([godot, "--headless", "--path", project, "--export-pack", PRESET_NAME, pack], check=True)
    if not os.path.exists(pack):
        sys.exit("the Godot export did not produce " + pack)
    return pack


def main():
    parser = argparse.ArgumentParser(description="Build a Dark Chaos 3.0 folder for the VPX GMC plugin")
    parser.add_argument("repo", help="clone of https://github.com/apophis79/darkchaos")
    parser.add_argument("out", help="folder for the table, created if needed")
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--godot", help="Godot 4.8 editor executable, to export the GMC project as " + PACK_NAME)
    source.add_argument("--pck", help="an already exported pack, copied as " + PACK_NAME)
    args = parser.parse_args()

    if shutil.which("vpxtool") is None:
        sys.exit("vpxtool not found on PATH: https://github.com/francisdb/vpxtool")
    os.makedirs(args.out, exist_ok=True)
    table = build_table(args.repo, args.out)
    if args.godot:
        pack = export_pack(args.repo, args.godot, args.out)
    else:
        pack = os.path.join(args.out, PACK_NAME)
        if os.path.lexists(pack):
            os.remove(pack)
        shutil.copy(args.pck, pack)
    print(table)
    print(pack)


if __name__ == "__main__":
    main()
