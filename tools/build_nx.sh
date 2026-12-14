#!/usr/bin/env bash
# Linux equivalent of tools/build_nx.ps1: fetches Box64, gpu/deps.txt and mesa-switch (Mesa 26.2.4),
# builds the Mesa Switch OpenGL/GLES SDK and then build-nx/dragons_crown_pro.nro.
# Needs a devkitPro install (e.g. the devkitpro/devkita64 Docker image) with
# switch-dev switch-sdl2 switch-freetype switch-libpng switch-glad switch-mesa,
# plus git, python3 (venv), flex, bison and pkg-config on the host.
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-$REPO/build-nx}"
DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
export DEVKITPRO

BOX64_COMMIT=3e5a0b5988435843a9a28534c08e97a2d34ed698
MESA_COMMIT=0ff52079ca9e9e837ed27eb95a8d239f439a1864   # tools/build_nx.ps1 pins 0ff5207
JOBS="${JOBS:-$(nproc)}"

step() { printf '\n==> %s\n' "$*"; }

fetch_repo() { # dir url commit [patch...]
    local dir="$1" url="$2" commit="$3"; shift 3
    if [[ -f "$dir/.dcp_commit" && "$(cat "$dir/.dcp_commit")" == "$commit" ]]; then return; fi
    step "Fetching $(basename "$dir") (${commit:0:7})"
    rm -rf "$dir"; mkdir -p "$dir"
    git -C "$dir" init --quiet
    git -C "$dir" config core.autocrlf false
    git -C "$dir" fetch --quiet --depth 1 "$url" "$commit"
    git -C "$dir" -c advice.detachedHead=false checkout --quiet FETCH_HEAD
    if [[ -f "$dir/.gitmodules" ]]; then
        git -C "$dir" submodule update --quiet --init --recursive --depth 1
    fi
    local p
    for p in "$@"; do
        [[ -f "$p" ]] || continue
        echo "    applying $(basename "$p")"
        git -C "$dir" apply "$p"
    done
    echo "$commit" > "$dir/.dcp_commit"
}

# 1. Video core dependencies (gpu/deps.txt) with their patches in gpu/patches/<name>/*.patch
step "Video core dependencies"
while read -r path url commit _; do
    [[ -z "${path:-}" || "$path" == \#* ]] && continue
    dir="$REPO/gpu/$path"
    leaf="$(basename "$path")"
    mapfile -t patches < <(ls "$REPO/gpu/patches/$leaf"/*.patch 2>/dev/null | sort || true)
    fetch_repo "$dir" "$url" "$commit" "${patches[@]}"
done < "$REPO/gpu/deps.txt"

# 2. Box64 with the Switch patch
fetch_repo "$REPO/third_party/box64" https://github.com/ptitSeb/box64.git "$BOX64_COMMIT" \
    "$REPO/patches/box64-switch.patch"

# 3. Python tools for Mesa (meson, mako, pyyaml, ninja) and a recent CMake
VENV="$REPO/.venv-nx"
if [[ ! -x "$VENV/bin/python" ]]; then
    step "Creating $VENV"
    python3 -m venv "$VENV"
fi
"$VENV/bin/pip" install --quiet --disable-pip-version-check meson mako pyyaml packaging ninja "cmake>=3.24"
export PATH="$VENV/bin:$DEVKITPRO/portlibs/switch/bin:$DEVKITPRO/devkitA64/bin:$DEVKITPRO/tools/bin:$PATH"

# 4. Mesa 26.2.4 Switch OpenGL/GLES SDK
MESA_DIR="$REPO/third_party/mesa-switch"
MESA_SDK="$MESA_DIR/mesa-install/opt/devkitpro/portlibs/switch"
if [[ "${STOCK_MESA:-0}" != 1 && ! -f "$MESA_SDK/lib/cmake/OpenGL/OpenGLConfig.cmake" ]]; then
    fetch_repo "$MESA_DIR" https://github.com/danfromtico/mesa-switch.git "$MESA_COMMIT" \
        "$REPO/patches/mesa-switch.patch"
    step "Building Mesa 26.2.4 Switch OpenGL/GLES SDK (one-time)"
    STAGE="$BUILD_DIR/mesa-cross"; mkdir -p "$STAGE"
    cat > "$STAGE/pkg-config-wrapper.sh" <<EOF
#!/bin/bash
export PKG_CONFIG_DIR= PKG_CONFIG_PATH= PKG_CONFIG_SYSROOT_DIR=
export PKG_CONFIG_LIBDIR=$DEVKITPRO/portlibs/switch/lib/pkgconfig
exec pkg-config --static "\$@"
EOF
    chmod +x "$STAGE/pkg-config-wrapper.sh"
    A64="$DEVKITPRO/devkitA64/bin"
    FLAGS="'-D__SWITCH__','-DHAVE_TIMESPEC_GET','-I$DEVKITPRO/portlibs/switch/include','-isystem','$DEVKITPRO/libnx/include','-march=armv8-a+crc+crypto','-mtune=cortex-a57','-mtp=soft','-fPIC','-ftls-model=local-exec','-ffunction-sections','-fdata-sections'"
    LFLAGS="'-march=armv8-a+crc+crypto','-mtune=cortex-a57','-mtp=soft','-fPIC','-ftls-model=local-exec','-L$DEVKITPRO/portlibs/switch/lib','-L$DEVKITPRO/libnx/lib','-lnx'"
    cat > "$STAGE/cross.txt" <<EOF
[binaries]
c = '$A64/aarch64-none-elf-gcc'
cpp = '$A64/aarch64-none-elf-g++'
ar = '$A64/aarch64-none-elf-gcc-ar'
nm = '$A64/aarch64-none-elf-nm'
strip = '$A64/aarch64-none-elf-strip'
pkg-config = '$STAGE/pkg-config-wrapper.sh'

[built-in options]
c_args = [$FLAGS]
c_link_args = [$LFLAGS]
cpp_args = [$FLAGS]
cpp_link_args = [$LFLAGS]

[host_machine]
system = 'horizon'
cpu_family = 'aarch64'
cpu = 'cortex-a57'
endian = 'little'

[target_machine]
system = 'horizon'
cpu_family = 'aarch64'
cpu = 'cortex-a57'
endian = 'little'
EOF
    MBUILD="$MESA_DIR/builddir-opengl"
    ( cd "$MESA_DIR"
      meson setup "$MBUILD" --wipe 2>/dev/null || true
      rm -rf "$MBUILD"
      meson setup "$MBUILD" --cross-file="$STAGE/cross.txt" --default-library=static \
        --prefix=/opt/devkitpro/portlibs/switch --libdir=lib --buildtype=release -Doptimization=2 \
        -Db_lto=false -Db_ndebug=true -Dvulkan-drivers= -Dgallium-drivers=nouveau -Dgallium-rusticl=false \
        -Dplatforms=switch -Degl-native-platform=switch -Dglx=disabled -Degl=enabled -Dopengl=true \
        -Dgles1=enabled -Dgles2=enabled -Dvideo-codecs= -Dshader-cache=enabled -Dxmlconfig=auto \
        -Dexpat=auto -Dtools=[] -Dllvm=disabled -Dshared-llvm=disabled -Dcpp_rtti=false -Dbuild-tests=false
      ninja -C "$MBUILD" -j"$JOBS"
      meson install -C "$MBUILD" --destdir "$MESA_DIR/mesa-install" )
    for pc in "$MESA_SDK"/lib/pkgconfig/*.pc; do
        sed -i 's|^prefix=.*|prefix=${pcfiledir}/../..|' "$pc"
    done
    mkdir -p "$MESA_SDK/lib/cmake/OpenGL"
    cp "$MESA_DIR/OpenGLConfig.cmake" "$MESA_SDK/lib/cmake/OpenGL/OpenGLConfig.cmake"
    echo "Mesa Switch SDK staged at $MESA_SDK"
fi

# 5. The .nro
step "Building dragons_crown_pro.nro"
EXTRA=()
if [[ "${STOCK_MESA:-0}" == 1 ]]; then
    EXTRA+=(-DDCP_USE_MESA_SWITCH=OFF)
else
    EXTRA+=(-DDCP_USE_MESA_SWITCH=ON "-DDCP_MESA_SWITCH_SDK=$MESA_SDK")
fi
export PKG_CONFIG_LIBDIR="$DEVKITPRO/portlibs/switch/lib/pkgconfig"
aarch64-none-elf-cmake -S "$REPO" -B "$BUILD_DIR" -DCMAKE_BUILD_TYPE=RelWithDebInfo \
    -DCMAKE_DEPENDS_USE_COMPILER=FALSE "${EXTRA[@]}"
cmake --build "$BUILD_DIR" -j"$JOBS"
ls -la "$BUILD_DIR/dragons_crown_pro.nro"
