#!/bin/bash

set -e

source ./platforms/config.sh

PLATFORM_DIR=android-arm64-v8a

echo "Building external libraries..."
echo "  VPINBALL_SHA: ${VPINBALL_SHA}"
echo "  GODOT_TAG: ${GODOT_TAG}"
echo ""

if [[ "$(uname)" == "Darwin" ]]; then
   NUM_PROCS=$(sysctl -n hw.ncpu)
else
   NUM_PROCS=$(nproc)
fi

if [ -z "${ANDROID_NDK_ROOT}" ]; then
   echo "ANDROID_NDK_ROOT is not set"
   exit 1
fi
if [ -z "${ANDROID_HOME}" ]; then
   export ANDROID_HOME="$(cd "${ANDROID_NDK_ROOT}/../.." && pwd)"
fi

mkdir -p "external/${PLATFORM_DIR}/${BUILD_TYPE}"
cd "external/${PLATFORM_DIR}/${BUILD_TYPE}"

#
# VPX plugin SDK headers
#

if [ -n "${VPINBALL_SOURCE_DIR}" ]; then
   echo "Using local vpinball source: ${VPINBALL_SOURCE_DIR} (unpinned)"
   VPINBALL_PLUGINS="${VPINBALL_SOURCE_DIR}/plugins/plugins"
else
   VPINBALL_FOUND_SHA="$([ -f vpinball/cache.txt ] && cat vpinball/cache.txt || echo "")"

   if [ "${VPINBALL_SHA}" != "${VPINBALL_FOUND_SHA}" ]; then
      echo "Downloading vpinball plugin SDK. Expected: ${VPINBALL_SHA}, Found: ${VPINBALL_FOUND_SHA}"

      rm -rf vpinball
      mkdir vpinball
      cd vpinball
      curl -sL https://github.com/vpinball/vpinball/archive/${VPINBALL_SHA}.tar.gz -o vpinball-${VPINBALL_SHA}.tar.gz
      tar xzf vpinball-${VPINBALL_SHA}.tar.gz "vpinball-${VPINBALL_SHA}/plugins/plugins"
      rm vpinball-${VPINBALL_SHA}.tar.gz
      echo "${VPINBALL_SHA}" > cache.txt
      cd ..
   fi
   VPINBALL_PLUGINS="vpinball/vpinball-${VPINBALL_SHA}/plugins/plugins"
fi

rm -rf ../../../third-party/include/plugins
mkdir -p ../../../third-party/include/plugins
cp "${VPINBALL_PLUGINS}"/*.h ../../../third-party/include/plugins/

#
# LibGodot (Godot built as a static library)
#
# The plugin's CMake links it into libGMCPlugin.so, the one library VPX links and its application packages.
#
# disable_path_overrides=no keeps --main-pack/--path, which the plugin uses to start a table's pack or project.
# sdl=no: VPX already links SDL3. swappy=no and opengl3=no: nothing is presented, and rendering is Vulkan.
#

GODOT_OPTIONS="platform=android arch=arm64 target=template_release library_type=static_library debug_symbols=no disable_path_overrides=no sdl=no accesskit=no swappy=no opengl3=no"
RUNTIME_DIR="../../../third-party/runtime-libs/${PLATFORM_DIR}"
PATCH_DIR="$(cd ../../../platforms/patches/godot && pwd)"
PATCH_HASH="$(cat "${PATCH_DIR}"/*.patch | git hash-object --stdin | cut -c1-12)"

# See "Godot patches" in the README. Later patches change lines of earlier ones, so a tree that has the last patch has them all.
apply_patches() {
   LAST_PATCH="$(ls "${PATCH_DIR}"/*.patch | tail -1)"
   if git -C "$1" apply --reverse --check "${LAST_PATCH}" 2>/dev/null; then
      echo "Patches already applied"
      return
   fi
   for PATCH in "${PATCH_DIR}"/*.patch; do
      echo "Applying $(basename "${PATCH}")"
      git -C "$1" apply "${PATCH}"
   done
}
GODOT_HEADER_DIR="../../../third-party/include/godot"

build_godot() {
   (cd "$1" && scons ${GODOT_OPTIONS} -j${NUM_PROCS})
   mkdir -p "${RUNTIME_DIR}" "${GODOT_HEADER_DIR}"
   cp "$1/core/extension/gdextension_interface.gen.h" "${GODOT_HEADER_DIR}/gdextension_interface.h"
   mkdir -p "${RUNTIME_DIR}/licenses"
   cp "$1/LICENSE.txt" "${RUNTIME_DIR}/licenses/godot-license.txt"
   cp "$1/COPYRIGHT.txt" "${RUNTIME_DIR}/licenses/godot-third-party.txt"
   cp "$1/bin/libgodot.android.template_release.arm64.a" "${RUNTIME_DIR}/libgodot.a"
}

if [ -n "${GODOT_SOURCE_DIR}" ]; then
   echo "Using local godot source: ${GODOT_SOURCE_DIR} (unpinned)"
   apply_patches "${GODOT_SOURCE_DIR}"
   build_godot "${GODOT_SOURCE_DIR}"
   rm -f "${RUNTIME_DIR}/cache.txt"
else
   GODOT_EXPECTED="${GODOT_TAG} ${PATCH_HASH} ${GODOT_OPTIONS}"
   GODOT_FOUND="$([ -f "${RUNTIME_DIR}/cache.txt" ] && cat "${RUNTIME_DIR}/cache.txt" || echo "")"

   if [ "${GODOT_EXPECTED}" != "${GODOT_FOUND}" ] || [ ! -f "${GODOT_HEADER_DIR}/gdextension_interface.h" ] || [ ! -f "${RUNTIME_DIR}/licenses/godot-license.txt" ]; then
      echo "Building godot. Expected: ${GODOT_EXPECTED}, Found: ${GODOT_FOUND}"

      rm -rf godot
      git clone --depth 1 --branch ${GODOT_TAG} https://github.com/godotengine/godot.git godot
      apply_patches godot
      build_godot godot
      echo "${GODOT_EXPECTED}" > "${RUNTIME_DIR}/cache.txt"
   fi
fi
