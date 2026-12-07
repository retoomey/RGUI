#!/usr/bin/env bash
set -euo pipefail

# Standard contained-folder Emscripten/WebGL2 build script for RGUI.
# By default, configures RGUI/BUILD_WEB and installs web assets into
# <PARENT_DIR>/share/rgui/web/ (index.html, rgui.js, rgui.wasm).

SCRIPT_DIR="$(cd -- "$(dirname -- "$0")" && pwd -P)"
PARENT_DIR="$(dirname -- "$SCRIPT_DIR")"

PREFIX="$PARENT_DIR"
BUILD_DIR="$SCRIPT_DIR/BUILD_WEB"
EMSDK_DIR=""
DRY_RUN=false
CONFIGURE_ONLY=false
CMAKE_ARGS=()

usage() {
    cat <<EOF
Usage: $(basename -- "$0") [OPTIONS] [CMAKE_ARGS...]

Configure, build, and install the RGUI Emscripten/WebGL2 client.

Options:
  --prefix=PATH      Install prefix (default: containing folder, $PARENT_DIR)
  --prefix PATH      Install prefix (space-separated form)
  --build=PATH       CMake build directory (default: $SCRIPT_DIR/BUILD_WEB)
  --build PATH       CMake build directory (space-separated form)
  --emsdk=PATH       Path to emsdk directory (auto-discovered if omitted)
  --emsdk PATH       Path to emsdk directory (space-separated form)
  --configure-only   Run CMake configure only; skip build and install
  --dry-run          Print commands without executing them
  -h, --help         Show this help message and exit

Any other arguments (e.g. -DCMAKE_BUILD_TYPE=Debug) are forwarded directly
to CMake during configure.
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
        --emsdk=*)
            EMSDK_DIR="${1#--emsdk=}"
            shift
            ;;
        --emsdk)
            if [[ $# -lt 2 ]]; then
                echo "Error: --emsdk requires a directory argument." >&2
                exit 1
            fi
            EMSDK_DIR="$2"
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
    exit 1
fi
PREFIX="$(cd -- "$PREFIX" && pwd -P)"

if [[ -z "$BUILD_DIR" ]]; then
    echo "Error: --build directory cannot be empty." >&2
    exit 1
fi

# Locate and source Emscripten SDK if emcmake is not already on PATH
if [[ -n "$EMSDK_DIR" ]]; then
    if [[ ! -f "$EMSDK_DIR/emsdk_env.sh" ]]; then
        echo "Error: '$EMSDK_DIR/emsdk_env.sh' not found." >&2
        exit 1
    fi
    # shellcheck disable=SC1091
    EMSDK_QUIET=1 source "$EMSDK_DIR/emsdk_env.sh"
elif ! command -v emcmake >/dev/null 2>&1; then
    for candidate in \
        "${EMSDK:-}" \
        "$PARENT_DIR/emsdk" \
        "$HOME/emsdk" \
        "/opt/emsdk"; do
        if [[ -n "$candidate" && -f "$candidate/emsdk_env.sh" ]]; then
            # shellcheck disable=SC1091
            EMSDK_QUIET=1 source "$candidate/emsdk_env.sh"
            break
        fi
    done
fi

if ! command -v emcmake >/dev/null 2>&1; then
    echo "Error: Could not find 'emcmake' in PATH or standard emsdk locations." >&2
    echo "Install emsdk into '$PARENT_DIR/emsdk' or pass --emsdk=/path/to/emsdk." >&2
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

# Reuse cached FetchContent sources from native BUILD/_deps when present
CACHED_FETCH_ARGS=()
if [[ -d "$SCRIPT_DIR/BUILD/_deps/imgui-src" ]]; then
    CACHED_FETCH_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_IMGUI=$SCRIPT_DIR/BUILD/_deps/imgui-src")
fi
if [[ -d "$SCRIPT_DIR/BUILD/_deps/sokol-src" ]]; then
    CACHED_FETCH_ARGS+=("-DFETCHCONTENT_SOURCE_DIR_SOKOL=$SCRIPT_DIR/BUILD/_deps/sokol-src")
fi

configure_cmd=(
    emcmake "$CMAKE_BIN"
    -S "$SCRIPT_DIR"
    -B "$BUILD_DIR"
    -DRGUI_BUILD_NATIVE=OFF
    -DRGUI_BUILD_WEB=ON
    "-DCMAKE_INSTALL_PREFIX=$PREFIX"
    ${CACHED_FETCH_ARGS[@]+"${CACHED_FETCH_ARGS[@]}"}
    ${CMAKE_ARGS[@]+"${CMAKE_ARGS[@]}"}
)
build_cmd=("$CMAKE_BIN" --build "$BUILD_DIR" "-j$CORES")
install_cmd=("$CMAKE_BIN" --install "$BUILD_DIR")

echo "RGUI source:    $SCRIPT_DIR"
echo "RGUI web build: $BUILD_DIR"
echo "Install prefix: $PREFIX"
echo "Web install:    $PREFIX/share/rgui/web"
echo "Emscripten:     $(command -v emcc)"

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
