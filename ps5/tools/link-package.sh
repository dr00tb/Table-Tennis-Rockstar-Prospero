#!/usr/bin/env bash
# Link the PS5 title from the archives CMake built, convert and sign it, and
# stage a runnable title folder.
#
#   ps5/tools/link-package.sh [BUILD_DIR]
#
# The console-specific link (linker script, libc bindings, RADV, FSELF
# conversion) is the work of the PS5 homebrew toolchain projects credited in
# ps5/README.md. Their GPL-3.0 tooling is not copied into this repository: it
# is read from a checkout of UnleashedRecomp-Prospero, PS5_TOOLING_ROOT
# (default research/UnleashedRecomp-Prospero), whose .deps directory also
# holds the SDK fork, the RADV archive and the zlib it bootstrapped.

set -euo pipefail

repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)
build=${1:-$repo/build/ps5}
tooling=${PS5_TOOLING_ROOT:-$repo/research/UnleashedRecomp-Prospero}
deps=$tooling/.deps
sdk=${PS5_SDK_ROOT:-$deps/native/ps5-payload-sdk}
radv=${RADV_ARCHIVE:-$deps/native/radv-release/lib/libvulkan_radeon.ps5.a}
title_id=$(python3 -I -c 'import json,sys; print(json.load(open(sys.argv[1]))["titleId"])' "$repo/ps5/sce_sys/param.json")

die() { echo "ERROR: $*" >&2; exit 2; }
[[ -f $build/link-archives.txt ]] || die "no link-archives.txt in $build; build the tabletennis_ps5 target first"
[[ -x $sdk/bin/prospero-lld ]] || die "PS5 SDK fork not found at $sdk (run the tooling's setup-native-dependencies.sh)"
[[ -f $radv ]] || die "RADV archive not found at $radv (run the tooling's build-radv.sh release)"
[[ -f $tooling/tools/radv-link.sh ]] || die "PS5 tooling not found at $tooling"

work=$build/package
obj=$work/obj
stubs=$work/stubs
mkdir -p "$obj" "$stubs"

cc() { PS5_PAYLOAD_SDK="$sdk" sh "$tooling/tooling/prospero-clang18" "$@"; }

# Host tool: ELF -> PS5 module conversion and FSELF signing.
native_tool=$work/ps5-native-tool
if [[ ! -x $native_tool ]]; then
    zlib_archive=$(find "$deps/native/zlib/root" -type f -name libz.a -print -quit)
    [[ -n $zlib_archive ]] || die "zlib not bootstrapped in $deps/native/zlib"
    "${CXX:-c++}" -std=c++20 -O2 -I "$deps/native/zlib/root/usr/include" \
        "$tooling/tooling/native/native_app_builder.cpp" \
        "$tooling/tooling/native/self_container.cpp" \
        "$tooling/tooling/native/elf_object.cpp" \
        "$tooling/tooling/native/sce_module_writer.cpp" \
        "$zlib_archive" -o "$native_tool"
fi

echo "==> [1/4] Startup code and AGC import stubs"
cc -std=c++20 -O2 -fno-exceptions -fno-rtti -ffunction-sections -fdata-sections \
    -c "$tooling/tooling/native/app_crt.cpp" -o "$obj/app_crt.o"
stub() {
    cc -std=c11 -O2 -fPIC -c "$tooling/$2" -o "$obj/$1_stub.o"
    "$sdk/bin/prospero-lld" --shared -soname "$1.prx" -o "$stubs/$1.so" "$obj/$1_stub.o"
}
stub libSceAgc vendor/ps5/sdk/stubs/agc_canary_link_stub.c
stub libSceAgcDriver vendor/ps5/sdk/stubs/agc_driver_canary_link_stub.c

echo "==> [2/4] Linking"
# shellcheck source=/dev/null
source "$tooling/tools/radv-link.sh"
radv_link_recipe "$tooling" "$sdk" "$radv" || die "link recipe failed"

mapfile -t archives < "$build/link-archives.txt"
# The runtime registers kernel exports, configuration variables and the GPU
# backend from static initializers, and the recompiled functions are reached
# through a table: nothing may be dropped as unreferenced.
whole=()
rest=()
for archive in "${archives[@]}"; do
    [[ -n $archive ]] || continue
    case $(basename "$archive") in
        libtabletennis_host.a|libtabletennis_recomp.a|librexgpu-xenos.a|librexruntime.a)
            whole+=("$archive") ;;
        *) rest+=("$archive") ;;
    esac
done

"$sdk/bin/prospero-lld" "${radv_linker_script[@]}" --eh-frame-hdr "${radv_link_flags[@]}" \
    --version-script "$tooling/tooling/native/app-symbols.map" --exclude-libs=ALL \
    -e _start -o "$work/llvm-pie.elf" \
    "$obj/app_crt.o" \
    --whole-archive "${whole[@]}" --no-whole-archive \
    --start-group "${rest[@]}" --end-group \
    "$stubs/libSceAgc.so" "$stubs/libSceAgcDriver.so" \
    "${radv_link_inputs[@]}" \
    --as-needed "$sdk"/target/lib/*.so

echo "==> [3/4] Converting and signing eboot.bin ($title_id)"
"$native_tool" link --in "$work/llvm-pie.elf" --out "$work/eboot.elf" \
    --stub-dir "$sdk/target/lib" --stub "$stubs/libSceAgc.so" \
    --stub "$stubs/libSceAgcDriver.so" --module-sdk 0x02000009 \
    --companion-sdk 0x08050001 --file-name eboot.elf

# A game process is not given these libraries: anything imported from them
# is a null pointer at run time (define it in ps5/src/ps5_glue.cpp instead).
if unloadable=$(llvm-readelf -dW "$work/eboot.elf" | grep -E 'NEEDED.*(libkernel_sys|libScePosixForWebKit)'); then
    echo "$unloadable" >&2
    llvm-nm -D --undefined-only "$work/llvm-pie.elf" | awk '{print $2}' | sort -u > "$work/imports.txt"
    for lib in libkernel_sys libScePosixForWebKit; do
        llvm-nm -D --defined-only "$sdk/target/lib/$lib.so" | awk '{print $3}' | sort -u |
            comm -12 - "$work/imports.txt" | sed "s/^/  candidate import from $lib: /" >&2
    done
    die "the title imports from a library the console does not load into games"
fi

dist=$repo/dist/ps5/$title_id
mkdir -p "$dist/sce_sys" "$dist/sce_module"
"$native_tool" self --sign --in "$work/eboot.elf" --out "$dist/eboot.bin" --magic 0x1D3D154F

echo "==> [4/4] Staging $dist"
cp "$repo/ps5/sce_sys/param.json" "$dist/sce_sys/param.json"
for asset in icon0.png pic0.dds pic1.dds snd0.at9; do
    [[ -f $repo/ps5/sce_sys/$asset ]] && cp "$repo/ps5/sce_sys/$asset" "$dist/sce_sys/$asset"
done
# Start-up splash (pic0) and home-screen background (pic1): the console wants
# 3840x2160 BC7 DDS files, made here from the one PNG kept in the repository.
if [[ -f $repo/ps5/sce_sys/background.png ]]; then
    dds_tool=$work/png_to_bc7_dds
    if [[ ! -x $dds_tool ]]; then
        dds_source=$tooling/tools/png_to_bc7_dds/png_to_bc7_dds.cpp
        "${CXX:-c++}" -std=c++20 -O3 -fopenmp -I"$tooling/thirdparty/stb" "$dds_source" -o "$dds_tool" 2>/dev/null \
            || "${CXX:-c++}" -std=c++20 -O3 -I"$tooling/thirdparty/stb" "$dds_source" -o "$dds_tool"
    fi
    if [[ ! -f $work/pic0.dds || $repo/ps5/sce_sys/background.png -nt $work/pic0.dds ]]; then
        "$dds_tool" "$repo/ps5/sce_sys/background.png" "$work/pic0.dds" >/dev/null
    fi
    cp "$work/pic0.dds" "$dist/sce_sys/pic0.dds"
    cp "$work/pic0.dds" "$dist/sce_sys/pic1.dds"
fi
[[ -f $tooling/runtime/libc.prx ]] || bash "$tooling/tools/rebuild-libc.sh"
cp "$tooling/runtime/libc.prx" "$dist/sce_module/libc.prx"
[[ -f $repo/ps5/rex_args.txt ]] && cp "$repo/ps5/rex_args.txt" "$dist/rex_args.txt"

# The console's kernel refuses to exec a file with no execute bit (EACCES at
# launch), and a restrictive umask on the build machine would leave it off.
chmod 755 "$dist" "$dist/sce_sys" "$dist/sce_module" "$dist/eboot.bin" "$dist/sce_module/libc.prx"
chmod 644 "$dist"/sce_sys/*
[[ -f $dist/rex_args.txt ]] && chmod 644 "$dist/rex_args.txt"

"$native_tool" self --inspect --file "$dist/eboot.bin"
printf 'Title staged: %s (eboot.bin %s bytes)\n' "$dist" "$(stat -c %s "$dist/eboot.bin")"
[[ -d $dist/game ]] || echo "Game data is not staged yet: run ps5/tools/extract_game.py (see ps5/README.md)."
