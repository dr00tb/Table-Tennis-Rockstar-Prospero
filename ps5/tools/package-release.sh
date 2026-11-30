#!/usr/bin/env bash
# Make the release archive from a staged title folder built with
# `ps5/build.sh --xex` (or --iso): the program, the scripts that add the
# game data from the user's own disc image, and the license texts. Game data
# is never packaged, even when the staged folder has it.
#
#   ps5/tools/package-release.sh VERSION [OUTPUT_DIR]
#
# VERSION is the bare version (0.1.0). Writes
# OUTPUT_DIR/TableTennisRecompiled-PS5-VERSION.zip (default dist/ps5).
set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
version=${1:?usage: package-release.sh VERSION [OUTPUT_DIR]}
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+([-.][0-9A-Za-z.]+)?$ ]] || { echo "ERROR: bad version: $version" >&2; exit 2; }
out=$(mkdir -p "${2:-$repo/dist/ps5}" && cd "${2:-$repo/dist/ps5}" && pwd)
tooling=${PS5_TOOLING_ROOT:-$repo/research/UnleashedRecomp-Prospero}
repository=${TT_REPOSITORY_URL:-https://github.com/dr00tb/Table-Tennis-Rockstar-Prospero}
title_id=$(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1]))["titleId"])' "$repo/ps5/sce_sys/param.json")
staged=$repo/dist/ps5/$title_id
[[ -f $staged/eboot.bin && -f $staged/sce_module/libc.prx && -f $staged/sce_sys/param.json ]] \
    || { echo "ERROR: no staged title in $staged; run ps5/build.sh first" >&2; exit 2; }

name=TableTennisRecompiled-PS5-$version
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
root=$work/$name
mkdir -p "$root/$title_id" "$root/tools/ps5/tools" "$root/tools/project/tools" "$root/licenses"

cp "$staged/eboot.bin" "$root/$title_id/"
cp -r "$staged/sce_sys" "$staged/sce_module" "$root/$title_id/"
cp "$repo/ps5/release/add-game-data.py" "$root/"
cp "$repo/ps5/tools/extract_game.py" "$repo/ps5/tools/patch_menu_ps5.py" "$root/tools/ps5/tools/"
# The Windows project's disc and menu tools, with whatever they import.
python3 -I - "$repo/project/tools" "$root/tools/project/tools" <<'PY'
import pathlib, re, shutil, sys
source, target = map(pathlib.Path, sys.argv[1:])
seen, todo = set(), ['disc_image', 'patch_menu']
while todo:
    module = todo.pop()
    path = source / f'{module}.py'
    if module in seen or not path.is_file():
        continue
    seen.add(module)
    shutil.copy(path, target)
    todo += re.findall(r'^\s*(?:from|import)\s+(\w+)', path.read_text(), re.M)
PY
cp "$repo/project/localization.json" "$root/tools/project/"  # the menu tools' label translations
sed -e "s|@VERSION@|$version|g" -e "s|@TAG@|ps5-v$version|g" -e "s|@REPOSITORY@|$repository|g" \
    "$repo/ps5/release/README.txt" > "$root/README.txt"

cp "$repo/LICENSE" "$root/licenses/LICENSE-MIT.txt"
[[ -d $repo/licenses ]] && cp -r "$repo/licenses/." "$root/licenses/"
[[ -f $tooling/COPYING ]] && cp "$tooling/COPYING" "$root/licenses/GPL-3.0.txt"
[[ -f $tooling/LICENSE ]] && cp "$tooling/LICENSE" "$root/licenses/GPL-3.0.txt"
rev() { git -C "$1" rev-parse HEAD 2>/dev/null || echo unknown; }
cat > "$root/SOURCES.txt" <<EOF
What eboot.bin and libc.prx in this package were built from.

This port (MIT):
  $repository  tag ps5-v$version  commit $(rev "$repo")
ReXGlue SDK v0.10.0 with the patches in ps5/sdk-patches of this port:
  https://github.com/rexglue/rexglue-sdk
PS5 toolchain, startup code, libc build and link recipe (GPL-3.0):
  https://github.com/Nazky/UnleashedRecomp-Prospero  commit $(rev "$tooling")
  which fetches the PS5 SDK fork (ps5-payload-sdk) and PS5_Mesa (RADV) at the
  revisions pinned in its tools/setup-native-dependencies.sh and tools/build-radv.sh.
The game code inside eboot.bin was generated from the retail default.xex with
ReXGlue's recompiler and is the property of the game's owners.

The complete build is ps5/build.sh in this port's repository.
EOF

# Nothing of the disc may be in the archive.
if find "$root" \( -name '*.rpf' -o -name '*.xex' -o -name '*.iso' -o -type d -name game \) | grep -q .; then
    echo "ERROR: game material found in the package tree" >&2; exit 1
fi
chmod -R u=rwX,go=rX "$root"
chmod 755 "$root/$title_id/eboot.bin" "$root/$title_id/sce_module/libc.prx" "$root/add-game-data.py"
rm -f "$out/$name.zip"
(cd "$work" && zip -qr9 "$out/$name.zip" "$name")
(cd "$out" && sha256sum "$name.zip" > "$name.zip.sha256")
echo "Release archive: $out/$name.zip ($(stat -c %s "$out/$name.zip") bytes)"
