#!/usr/bin/env bash
set -euo pipefail

# Standard contained-folder sibling build script for RGUI.
# By default, configures RGUI/BUILD and installs binaries into the containing
# parent directory (e.g., MRMS_YYYYMMDD/bin), matching sibling RAPIO /
# MRMS-WDSSII / MRMS-HYDRO builds.

SCRIPT_DIR="$(cd -- "$(dirname -- "$0")" && pwd -P)"
PARENT_DIR="$(dirname -- "$SCRIPT_DIR")"

PREFIX="$PARENT_DIR"
BUILD_DIR="$SCRIPT_DIR/BUILD"
DRY_RUN=false
CONFIGURE_ONLY=false
CMAKE_ARGS=()

usage() {
    cat <<EOF
Usage: $(basename -- "$0") [OPTIONS] [CMAKE_ARGS...]

Configure, build, and install RGUI into a sibling containing build folder.

Options:
  --prefix=PATH      Install prefix (default: containing folder, $PARENT_DIR)
  --prefix PATH      Install prefix (space-separated form)
  --build=PATH       CMake build directory (default: $SCRIPT_DIR/BUILD)
  --build PATH       CMake build directory (space-separated form)
  --configure-only   Run CMake configure only; skip build and install
  --dry-run          Print commands without executing them
  -h, --help         Show this help message and exit

Any other arguments (e.g. -DRGUI_RPATH_MODE=RELOCATABLE, -DCMAKE_BUILD_TYPE=Debug)
are forwarded directly to CMake during configure.
EOF
}

while [[ $# -gt 0 ]]; do
    case "$1" in
        -h|--help)
            usage
            exit 0
            ;;
        --dry-run)
            DRY_RUN=true
            shift
            ;;
        --configure-only)
            CONFIGURE_ONLY=true
            shift
            ;;
        --prefix=*)
            PREFIX="${1#--prefix=}"
            shift
            ;;
        --prefix)
            if [[ $# -lt 2 ]]; then
                echo "Error: --prefix requires a directory argument." >&2
                exit 1
            fi
            PREFIX="$2"
            shift 2
            ;;
        --build=*)
            BUILD_DIR="${1#--build=}"
            shift
            ;;
        --build)
            if [[ $# -lt 2 ]]; then
                echo "Error: --build requires a directory argument." >&2
                exit 1
            fi
            BUILD_DIR="$2"
            shift 2
            ;;
        *)
            CMAKE_ARGS+=("$1")
            shift
            ;;
    esac
done

if [[ -z "$PREFIX" || ! -d "$PREFIX" ]]; then
    echo "Error: Install prefix directory '$PREFIX' does not exist." >&2
    echo "Ensure the containing build folder exists and RAPIO is already installed there." >&2
    exit 1
fi
PREFIX="$(cd -- "$PREFIX" && pwd -P)"

if [[ -z "$BUILD_DIR" ]]; then
    echo "Error: --build directory cannot be empty." >&2
    exit 1
fi

CMAKE_BIN=""
if command -v cmake >/dev/null 2>&1; then
    CMAKE_BIN="cmake"
elif command -v cmake3 >/dev/null 2>&1; then
    CMAKE_BIN="cmake3"
else
    echo "Error: Could not find 'cmake' or 'cmake3' in PATH." >&2
    exit 1
fi

if command -v nproc >/dev/null 2>&1; then
    CORES="$(nproc)"
elif [[ "${OSTYPE:-}" == darwin* ]] && command -v sysctl >/dev/null 2>&1; then
    CORES="$(sysctl -n hw.ncpu)"
else
    CORES=1
fi

configure_cmd=("$CMAKE_BIN" -S "$SCRIPT_DIR" -B "$BUILD_DIR" "-DCMAKE_INSTALL_PREFIX=$PREFIX" ${CMAKE_ARGS[@]+"${CMAKE_ARGS[@]}"})
build_cmd=("$CMAKE_BIN" --build "$BUILD_DIR" "-j$CORES")
install_cmd=("$CMAKE_BIN" --install "$BUILD_DIR")

echo "RGUI source:    $SCRIPT_DIR"
echo "RGUI build:     $BUILD_DIR"
echo "Install prefix: $PREFIX"

if [[ "$DRY_RUN" == true ]]; then
    echo "[dry-run] ${configure_cmd[*]}"
    if [[ "$CONFIGURE_ONLY" == false ]]; then
        echo "[dry-run] ${build_cmd[*]}"
        echo "[dry-run] ${install_cmd[*]}"
    fi
    exit 0
fi

"${configure_cmd[@]}"

if [[ "$CONFIGURE_ONLY" == false ]]; then
    "${build_cmd[@]}"
    "${install_cmd[@]}"
fi
