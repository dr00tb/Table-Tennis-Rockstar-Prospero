#!/usr/bin/env bash
# Build the PlayStation 5 title on Linux x86_64 from your own verified retail ISO.
#
#   ps5/build.sh --iso PATH [--jobs N] [--skip-game-data]
#   ps5/build.sh --xex PATH [--jobs N]
#
# --xex builds the executable alone from the disc's default.xex (checked by
# hash), for a release build that has no disc image at hand: no game data is
# extracted, and the staged folder is completed later from an ISO with the
# release package's add-game-data.py.
#
# Steps: bootstrap the PS5 SDK fork and the RADV driver (through the tooling
# checkout, see ps5/README.md), fetch ReXGlue SDK v0.10.0 and apply the PS5
# patches, build the host recompiler, extract default.xex and generate the game
# code, cross-compile everything, link and sign eboot.bin, and extract the game
# data into the staged title folder dist/ps5/<TITLE_ID>.
set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
tooling=${PS5_TOOLING_ROOT:-$repo/research/UnleashedRecomp-Prospero}
rexglue_repo="https://github.com/rexglue/rexglue-sdk"
rexglue_tag="v0.10.0"
rexglue_commit="f5337cdc947ff6d4c4196737e2c807a48f2a1fc2"
sdk_src=${REXSDK_DIR:-$repo/.tools/rexglue-ps5-src}

iso=""
xex=""
jobs=$(nproc)
game_data=1
die() { echo "ERROR: $*" >&2; exit 1; }
stage() { echo "==> $*"; }
while (($#)); do
    case "$1" in
        --iso) iso=${2:?--iso needs a path}; shift ;;
        --iso=*) iso=${1#*=} ;;
        --xex) xex=${2:?--xex needs a path}; shift ;;
        --xex=*) xex=${1#*=} ;;
        --jobs|-j) jobs=${2:?--jobs needs a number}; shift ;;
        --jobs=*) jobs=${1#*=} ;;
        --skip-game-data) game_data=0 ;;
        -h|--help) sed -n '2,16p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) die "unknown argument: $1" ;;
    esac
    shift
done
[[ -n $iso || -n $xex ]] || die "select your retail ISO with --iso PATH"
[[ -z $iso || -z $xex ]] || die "give either --iso or --xex"
if [[ -n $iso ]]; then
    iso=$(realpath -e "$iso") || die "ISO not found"
else
    xex=$(realpath -e "$xex") || die "default.xex not found"
    game_data=0
fi
[[ $jobs =~ ^[0-9]+$ ]] && ((jobs >= 1 && jobs <= 64)) || die "--jobs must be between 1 and 64"
for tool in python3 cmake ninja clang clang++ git meson llvm-ar; do
    command -v "$tool" >/dev/null || die "missing $tool"
done
(($(clang++ -dumpversion | cut -d. -f1) >= 19)) || die "clang 19 or newer is required"
[[ -f $tooling/tools/build-radv.sh ]] || die "PS5 tooling checkout not found at $tooling (set PS5_TOOLING_ROOT)"

run_tools() { python3 -I -c "import sys; sys.path.insert(0, sys.argv[1]); $1" "$repo/project/tools" "${@:2}"; }

check_xex='import hashlib, pathlib
from disc_image import XEX_SHA256
if hashlib.sha256(pathlib.Path(sys.argv[2]).read_bytes()).hexdigest() != XEX_SHA256:
    raise SystemExit("Unsupported game executable. Expected the retail USA/Europe release (Title ID 545407DF).")'
if [[ -n $iso ]]; then
    stage "Checking the disc image"
    run_tools "from disc_image import validate; validate(sys.argv[2])" "$iso"
else
    stage "Checking the game executable"
    run_tools "$check_xex" "$xex"
fi

stage "PS5 SDK fork and RADV driver"
bash "$tooling/tools/setup-native-dependencies.sh" >/dev/null
bash "$tooling/tools/build-radv.sh" release
export PS5_SDK_ROOT=$tooling/.deps/native/ps5-payload-sdk

stage "ReXGlue SDK $rexglue_tag with PS5 patches"
patches=("$repo"/ps5/sdk-patches/*.patch)
stamp=$(cat "${patches[@]}" | sha256sum | cut -c1-16)
if [[ ! -d $sdk_src/.git ]]; then
    # Dozens of submodules from as many hosts: allow for a failed connection.
    for attempt in 1 2 3; do
        git clone --recursive --depth 1 --shallow-submodules --branch "$rexglue_tag" "$rexglue_repo" "$sdk_src" && break
        rm -rf "$sdk_src"
        ((attempt < 3)) || die "could not fetch ReXGlue SDK $rexglue_tag"
        sleep 20
    done
fi
if [[ $(cat "$sdk_src/.tt-ps5-patches" 2>/dev/null) != "$stamp" ]]; then
    [[ $(git -C "$sdk_src" rev-parse HEAD) == "$rexglue_commit" ]] \
        || die "$sdk_src is not ReXGlue $rexglue_tag ($rexglue_commit)"
    git -C "$sdk_src" checkout -q -- .
    git -C "$sdk_src" clean -qfd
    for patch in "${patches[@]}"; do
        git -C "$sdk_src" apply "$patch" || die "SDK patch does not apply: $patch"
    done
    echo "$stamp" > "$sdk_src/.tt-ps5-patches"
fi

stage "Host recompiler"
rexglue=$sdk_src/out/linux-amd64/Release/rexglue
if [[ ! -x $rexglue ]]; then
    (cd "$sdk_src" && cmake --preset linux-amd64 >/dev/null \
        && cmake --build --preset linux-amd64-release --parallel "$jobs" --target rexglue) \
        || die "host recompiler build failed"
fi
[[ $("$rexglue" --version) == 0.10.0 ]] || die "unexpected recompiler version"

stage "Generating the game code from your disc"
if [[ -n $iso ]]; then
    run_tools "from disc_image import extract; extract(sys.argv[2], sys.argv[3])" "$iso" "$repo"
else
    mkdir -p "$repo/private_work"
    [[ $xex -ef $repo/private_work/default.xex ]] || cp "$xex" "$repo/private_work/default.xex"
fi
# Regenerate from scratch, then apply the hash-checked edits (sign-in and
# offline answers, tolerated null calls, intro skip, pacing hook).
(cd "$repo" && "$rexglue" codegen project/tabletennis_manifest.toml --ignore-stamp)
run_tools "from patch_native import patch; patch(sys.argv[2])" "$repo/project/generated/default"
python3 -I "$repo/ps5/tools/patch_generated_ps5.py" "$repo/project/generated/default"

stage "Cross-compiling for PS5"
cmake -S "$repo/ps5" -B "$repo/build/ps5" -G Ninja \
    "-DCMAKE_TOOLCHAIN_FILE=$repo/ps5/cmake/ps5-toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release "-DREXSDK_DIR=$sdk_src" >/dev/null
cmake --build "$repo/build/ps5" --parallel "$jobs" --target tabletennis_ps5

stage "Linking and packaging"
PS5_TOOLING_ROOT=$tooling bash "$repo/ps5/tools/link-package.sh" "$repo/build/ps5"

if ((game_data)); then
    stage "Extracting the game data"
    python3 -I "$repo/ps5/tools/extract_game.py" --iso "$iso"
    stage "Creating the console menu from the disc's own"
    python3 "$repo/ps5/tools/patch_menu_ps5.py" "$repo/dist/ps5/PPSA99911/game"
fi
echo "Done. Copy the folder under dist/ps5/ to /data/homebrew/ on the console (see ps5/README.md)."
