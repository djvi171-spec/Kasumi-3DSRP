#!/usr/bin/env bash
# Build the 3DSRP fork of Chiaki-ng. For an offline build, RP_REPO may
# point at a local Git checkout containing the same commit.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${DEVKITPRO:?Set DEVKITPRO to your devkitPro installation}"
export DEVKITARM="$DEVKITPRO/devkitARM" CTRULIB="$DEVKITPRO/libctru" PORTLIBS="$DEVKITPRO/portlibs/3ds"
export PATH="$DEVKITARM/bin:$DEVKITPRO/tools/bin:$PATH"

rev=a50a310b05dbf15a93d0610862c5a2815d9ed8c4
out=build-chiaki
src=$out/chiaki-ng
mkdir -p "$out"
if [[ ! -f "$out/revision" || $(<"$out/revision") != "$rev" || ! -f "$src/CMakeLists.txt" ]]; then
    if [[ -z ${RP_REPO:-} ]]; then
        RP_REPO="$out/3dsrp.git"
        git init -q --bare "$RP_REPO"
        git -C "$RP_REPO" fetch --no-tags --depth=1 https://github.com/aurorastudios84/3dsrp.git "$rev"
    fi
    git -C "$RP_REPO" archive "$rev:source" chiaki-ng | tar -x -C "$out"
    echo "$rev" > "$out/revision"
fi

cmake -S "$src" -B "$src/build-3ds" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=cmake/3ds.cmake \
    -DCHIAKI_ENABLE_CLI=OFF -DCHIAKI_ENABLE_GUI=OFF -DCHIAKI_ENABLE_TESTS=OFF \
    -DCHIAKI_LIB_ENABLE_MBEDTLS=ON -DCHIAKI_LIB_ENABLE_OPUS=ON \
    -DCHIAKI_USE_SYSTEM_NANOPB=OFF -DCHIAKI_USE_SYSTEM_JERASURE=OFF \
    -DCHIAKI_ENABLE_FFMPEG_DECODER=OFF -DCHIAKI_ENABLE_PI_DECODER=OFF
cmake --build "$src/build-3ds" --target chiaki-lib -j4
