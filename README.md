# RGUI — RAPIO GUI

![C++17](https://img.shields.io/badge/Language-C%2B%2B17-blue.svg)
![Graphics](https://img.shields.io/badge/Graphics-SDL2%20%7C%20Sokol%20%7C%20Dear%20ImGui-informational.svg)
![Platform: Linux | WebAssembly](https://img.shields.io/badge/Platform-Linux%20%7C%20WebAssembly-success.svg)

## Overview

**RGUI** (the **RAPIO GUI**) is a modern graphical display suite for visualizing real-time and archived meteorological radar and multi-sensor data powered by **RAPIO**.

At the [National Severe Storms Laboratory (NSSL)](https://www.nssl.noaa.gov), real-time weather prediction, severe storm analysis, and multi-radar merging rely on systems such as the [Warning Decision Support System — Integrated Information (WDSS-II)](http://www.wdssii.org) and the [Multi-Radar Multi-Sensor System (MRMS)](https://www.nssl.noaa.gov/projects/mrms/). **RGUI** is a modern C++17 port of the legacy **WDSS-II `wg` display** (`MRMS-WDSSII/w2tools/wxDisplay`), replacing legacy GTK/wxWidgets and fixed-function OpenGL with a portable **SDL2 + Sokol GFX + Dear ImGui (docking)** architecture backed by RAPIO.

Key highlights include:
- **Modern Graphics & UI Stack**: Written in C++17 using SDL2 windowing/input, Sokol GFX (OpenGL 3.3 Core on native desktop, WebGL2 / GLES3 in the browser), and Dear ImGui (docking branch).
- **Dual Native Desktop & Web Deployment**: Builds both a standalone native Linux desktop executable (`rgui`) and an Emscripten/WebGL2 browser client (`rgui.wasm`) served by `rgui_server`, sharing the same RAPIO-free `rgui_core` display engine.
- **Interactive Radar & Volume Analysis**: Synchronized multi-pane layouts with link groups, 3D Earth/PPI rendering, live linked cursor PPI readouts, an interactive **2D Table** numeric grid inspector (pin, camera, and mouse tracking), dynamic **2D/3D Vertical Slice** cross-sections with draggable transect lines and 3D curtains, and **3D CAPPI** views (see [Example Images](#example-images)).
- **RAPIO & Legacy Compatibility**: Powered by `librapio` for real-time and archived data ingest, integrates as standard `rapio::RAPIOProgram` tools (`rgui`, `rgui_server`), and reads legacy `~/.wgpref` preference files as well as `w2config` colormaps and map overlays.
- **Asynchronous Non-Blocking Loading**: Background data loading and an LRU product cache keep the display responsive while stepping through times, tilts, and full radar volumes.

## Project Components

RGUI is organized into dedicated components separating the core display engine from native RAPIO I/O, HTTP streaming, and WebAssembly support:

- **`display/` (`rgui_core`)**:  
  Platform- and RAPIO-independent C++17 display engine containing the Dear ImGui interface, Sokol GFX renderer, camera, picking/readout, 2D Table, Vertical Slice, CAPPI, and abstract `IDataBackend` / `IPlatform` interfaces.
- **`native/` (`rgui`, `rgui_rapio_service`)**:  
  Standalone native desktop RAPIO GUI executable (`rgui`), background worker backend, and `RgRapioService` bridging RAPIO data sources, colormaps, and maps.
- **`server/` (`rgui_server`)**:  
  HTTP/REST backend server built on `rapio::RAPIOProgram` and `rapio::WebServer` that hosts the WebAssembly client and streams compressed product, volume, colormap, Earth, and shapefile map payloads over `/api/*`.
- **`web/` (`rgui.wasm`)**:  
  Emscripten / WebGL2 browser client (`rgMainWeb.cpp`, `shell.html`), HTTP fetch backend (`rgWebBackend`), browser `localStorage` / PNG download platform (`rgWebPlatform`), and a self-contained mock demo mode (`?mock=1`).
- **`protocol/` (`rgui_protocol`)**:  
  Compact binary wire codecs (`RGPD`, `RGVL`, `RGIM`, `RGPL`) and JSON serialization shared between `rgui_server` and the WebAssembly client.
- **`cmake/`**:  
  Third-party dependency pins (`dependencies.cmake`) and multi-build RPATH configuration (`RPathConfig.cmake`).

## Standard Contained-Folder Layout

All sibling repositories share a common containing build directory that serves as `CMAKE_INSTALL_PREFIX`:

```text
MRMS_YYYYMMDD/
├── bin/                   # Installed executables (rgui, rgui_server, rcopy, w2...)
├── include/               # Installed headers (e.g., include/rapio/)
├── lib64/ (or lib/)       # Installed shared libraries and CMake config packages
├── share/
│   └── rgui/web/          # Installed WebAssembly assets (index.html, rgui.js, rgui.wasm)
├── RAPIO/
├── MRMS-WDSSII/
├── MRMS-HYDRO/
└── RGUI/
    ├── BUILD/             # Out-of-source native CMake build directory
    └── BUILD_WEB/         # Out-of-source Emscripten WebAssembly build directory
```

## Prerequisites

- An installed `RAPIO` in `<MRMS_BUILD_DIR>` (for example `/path/to/MRMS_YYYYMMDD`) containing:
  - `<MRMS_BUILD_DIR>/lib64/cmake/rapio/rapioConfig.cmake` (or `lib/cmake/rapio/rapioConfig.cmake` depending on OS `GNUInstallDirs`)
  - `<MRMS_BUILD_DIR>/include/rapio/`
  - `<MRMS_BUILD_DIR>/lib64/librapio.so` (or `lib/librapio.so`)
- System packages: OpenGL, X11/SDL2 build dependencies, `libpng`, `zlib`, `Boost` (required by `rapio::rapio`).
- CMake fetches `SDL2`, `Dear ImGui`, and `Sokol` automatically (or uses local checkouts via `-DFETCHCONTENT_SOURCE_DIR_{SDL2,IMGUI,SOKOL}=...`).
- Optional: Emscripten SDK (`emsdk`) for building the WebAssembly / WebGL2 web client.

## Building using CMake

### Native Desktop & Server (`./autogen.sh`)

From inside `RGUI`, run `./autogen.sh` to perform the standard contained-folder build:

```bash
cd MRMS_YYYYMMDD/RGUI
./autogen.sh
```

By default, `./autogen.sh`:
- Configures `RGUI/BUILD` (`-S <RGUI> -B <RGUI>/BUILD`)
- Sets `CMAKE_INSTALL_PREFIX` to the containing parent directory (`MRMS_YYYYMMDD`)
- Builds with all available CPU cores (`cmake --build ... -j`)
- Installs `rgui` and `rgui_server` into `MRMS_YYYYMMDD/bin/` (`cmake --install ...`)

Supported options:
- `--prefix=PATH` / `--prefix PATH`: Override the install prefix (default: containing parent directory)
- `--build=PATH` / `--build PATH`: Override the CMake build directory (default: `RGUI/BUILD`)
- `--configure-only`: Run CMake configure only; skip build and install
- `--dry-run`: Print the resolved CMake commands without executing them
- `-h`, `--help`: Show usage information

Any extra arguments are forwarded directly to CMake configure, for example:

```bash
./autogen.sh -DRGUI_RPATH_MODE=RELOCATABLE
./autogen.sh -DCMAKE_BUILD_TYPE=Debug
```

### WebAssembly / WebGL2 Client (`./autogen_web.sh`)

From inside `RGUI`, run `./autogen_web.sh` to build the WebAssembly / WebGL2 client:

```bash
cd MRMS_YYYYMMDD/RGUI
./autogen_web.sh
```

By default, `./autogen_web.sh`:
- Auto-discovers `emsdk` (from `$EMSDK`, `<PARENT_DIR>/emsdk`, `~/emsdk`, or `/opt/emsdk`, or via `--emsdk=PATH`)
- Configures `RGUI/BUILD_WEB` with `emcmake cmake` (`-DRGUI_BUILD_NATIVE=OFF -DRGUI_BUILD_WEB=ON`)
- Reuses cached FetchContent sources from `RGUI/BUILD/_deps` when present
- Installs `index.html`, `rgui.js`, and `rgui.wasm` into `MRMS_YYYYMMDD/share/rgui/web/`

Supported options:
- `--prefix=PATH` / `--prefix PATH`: Override the install prefix (default: containing parent directory)
- `--build=PATH` / `--build PATH`: Override the CMake build directory (default: `RGUI/BUILD_WEB`)
- `--emsdk=PATH` / `--emsdk PATH`: Path to the `emsdk` directory
- `--configure-only`: Run CMake configure only; skip build and install
- `--dry-run`: Print the resolved CMake commands without executing them
- `-h`, `--help`: Show usage information

#### Optional Leaflet + ImGui Experiment (`RGUI_BUILD_LEAFLET_EXPERIMENT`)

The legacy Emscripten Dear ImGui-over-Leaflet overlay experiment (moved from `RAPIO/programs/RESTserver`) is kept under `experiments/leaflet_imgui/` and is `OFF` by default. To build and install it into `<prefix>/share/rgui/leaflet_experiment/`:

```bash
./autogen_web.sh -DRGUI_BUILD_LEAFLET_EXPERIMENT=ON
```

It can be served alongside RAPIO tile endpoints using `rTileServer --root=<prefix>/share/rgui/leaflet_experiment`.

### Manual CMake Build

If you prefer invoking CMake directly from the containing build directory:

```bash
export MRMS_BUILD_DIR=/path/to/MRMS_YYYYMMDD

cmake -S "${MRMS_BUILD_DIR}/RGUI" \
      -B "${MRMS_BUILD_DIR}/RGUI/BUILD" \
      -DCMAKE_INSTALL_PREFIX="${MRMS_BUILD_DIR}"

cmake --build "${MRMS_BUILD_DIR}/RGUI/BUILD" -j"$(nproc)"
cmake --install "${MRMS_BUILD_DIR}/RGUI/BUILD"
```

### RAPIO Discovery and RPATH Isolation

`find_package(rapio REQUIRED PATHS "${CMAKE_INSTALL_PREFIX}" NO_DEFAULT_PATH)` locks RAPIO lookup strictly to `${CMAKE_INSTALL_PREFIX}` so sibling builds do not accidentally link against a different installation.

`RGUI_RPATH_MODE=ABSOLUTE` (default) embeds `${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_LIBDIR}` as `RPATH`/`RUNPATH` in both `${CMAKE_INSTALL_PREFIX}/bin/rgui` and `${CMAKE_INSTALL_PREFIX}/bin/rgui_server` for multi-build isolation across dated build directories. Set `-DRGUI_RPATH_MODE=RELOCATABLE` (`$ORIGIN/../<libdir>`) or `-DRGUI_RPATH_MODE=OFF` to override.

## Running the RAPIO GUI

### Standalone Desktop (`rgui`)

```bash
# Optional environment overrides (auto-discovered when standard config paths exist):
export W2_CONFIG_LOCATION=/path/to/w2config
export RAPIO_CONFIG_LOCATION=/path/to/RAPIOConfig

/path/to/MRMS_YYYYMMDD/bin/rgui -c ~/.wgpref -p 5
```

- `-c <file>`: WG/RGUI preference file (defaults to `~/.wgpref`)
- `-p <seconds>`: Source polling interval in seconds (default: `5`)
- `--help` / `-h`: Print full `rapio::RAPIOProgram` options

### Web Server & Browser Client (`rgui_server`)

```bash
# Automatically loads ~/.wgpref when no --source or --sources-xml is passed:
/path/to/MRMS_YYYYMMDD/bin/rgui_server --port=8080

# Or specify an explicit preference file, allow-listed source, or webroot:
/path/to/MRMS_YYYYMMDD/bin/rgui_server --port=8080 -c ~/.wgpref
/path/to/MRMS_YYYYMMDD/bin/rgui_server --port=8080 --source KTLX=/path/to/code_index.xml
```

- `--port=<port>`: HTTP port to listen on (default: `8080`)
- `-c <file>`: Preference file to load sources and maps from (defaults to `~/.wgpref` when neither `--source` nor `--sources-xml` is provided)
- `--source name=url[@historyMin]`: Allow-listed data source (repeatable or `;`-separated)
- `--sources-xml <file>`: XML file containing `<sources>` or `<w2pref>`
- `--webroot <dir>`: Static web asset directory (default: `<prefix>/share/rgui/web`)

Once running, open `http://127.0.0.1:8080/` in a WebGL2-capable browser (or `http://127.0.0.1:8080/?mock=1` for the self-contained mock dataset).

## Maps & Shapefiles

A pre-validated map bundle containing `maps/maps.xml` (143 entries), Earth base textures (`earth_1024.ppm`, `earth_2048.ppm`, `earth_2400.ppm`), and 142 WGS84 ESRI shapefiles is available as a GitHub release:

- **[maps-v1.0.tar.gz](https://github.com/retoomey/RGUI/releases/download/maps-v1.0/maps-v1.0.tar.gz)**

Download and unpack the archive (extracts cleanly into a single top-level `RGUIMAPS/` directory):

```bash
curl -LO https://github.com/retoomey/RGUI/releases/download/maps-v1.0/maps-v1.0.tar.gz
tar -xzf maps-v1.0.tar.gz
```

See `RGUIMAPS/README.txt` inside the extracted archive for full installation instructions (installing into `~/w2config` or `RAPIOConfig`, or configuring `W2_CONFIG_LOCATION` / `RAPIO_CONFIG_LOCATION`) and details on RAPIO's configuration search order.

## Third-Party Requirements and External Libraries

- **[RAPIO](https://github.com/retoomey/RAPIO)**: Core data I/O, colormaps, `RAPIOProgram`, and `WebServer` (from the sibling `RAPIO` installation).
- **[SDL2](https://www.libsdl.org/)** (`release-2.30.10`): Cross-platform windowing, OpenGL/WebGL context creation, and input handling.
- **[Sokol](https://github.com/floooh/sokol)**: Lightweight header-only graphics abstraction (`sokol_gfx`, `sokol_imgui`) targeting OpenGL 3.3 Core and WebGL2/GLES3.
- **[Dear ImGui](https://github.com/ocornut/imgui)** (`v1.92.9b-docking`): Immediate-mode GUI with multi-pane docking support.
- **[Boost C++](https://www.boost.org/)**, `libpng`, `zlib`: Native/server dependencies and binary payload compression.
- **[Emscripten](https://emscripten.org/)**: Optional SDK for compiling the RAPIO GUI to WebAssembly / WebGL2.

## Example Images

* RAPIO GUI (RGUI) showing May 3, 1999 KTLX Reflectivity with the interactive 2D Table grid tracker
![RGUI 2D Table and Reflectivity](images/rgui001.png?raw=true "RAPIO GUI 2D Table and KTLX Reflectivity")
* RAPIO GUI (RGUI) showing a dynamic 2D and 3D Vertical Slice cross-section through the May 3, 1999 KTLX supercell
![RGUI Vertical Slice](images/rgui002.png?raw=true "RAPIO GUI 2D and 3D Vertical Slice")
* RAPIO GUI (RGUI) showing a 3D Isosurface chart with nested translucent reflectivity shells, 2D composite floor map, and interactive bounding box over the May 4, 1999 KTLX supercell
![RGUI 3D Isosurface](images/rgui007.png?raw=true "RAPIO GUI 3D Isosurface Chart and Bounding Box")
* RAPIO GUI (RGUI) synchronized multi-pane view comparing May 4, 1999 KTLX Reflectivity and Velocity with linked cursor readouts
![RGUI Synchronized Multi-Pane View](images/rgui003.png?raw=true "RAPIO GUI Synchronized Reflectivity and Velocity Panes")
* RAPIO GUI (RGUI) 3D Earth horizon view of May 4, 1999 KTLX Reflectivity with custom red theme, top color key, and HUD Loop Bar controls
![RGUI 3D Horizon View and Loop Bar](images/rgui004.png?raw=true "RAPIO GUI 3D Horizon View and Loop Bar")
* RAPIO GUI (RGUI) multi-pane docking layout showing a main 3D KTLX Reflectivity view alongside multiple 3D Earth camera perspectives
![RGUI Multi-Pane 3D Earth Layout](images/rgui005.png?raw=true "RAPIO GUI Multi-Pane 3D Earth Layout")
* RAPIO GUI (RGUI) WebAssembly/WebGL2 browser client showing May 4, 1999 KTLX Reflectivity with labeled Oklahoma county boundaries, the May 3, 1999 tornado damage tracks, and the interactive Add Map Overlay browser with live shapefile preview
![RGUI Web Client and Add Map Overlay Dialog](images/rgui006.png?raw=true "RAPIO GUI Web Client and Add Map Overlay Dialog")
