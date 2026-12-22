# Block Jumper (Isometric 2.5D Showcase — Aion SDK 2.0.1)

**Block Jumper** is an official standalone showcase game built on **Aion Engine SDK 2.0.1**, demonstrating a complete 2.5D isometric arcade platformer with multi-backend RHI rendering (**Vulkan**, **OpenGL**, and **WebGL 2**), offline `.aionpkg` asset cooking (`aion-cooker`), `InstancedMesh` environment batching, dual-cubemap `SetEnvironmentTransition` skybox and IBL crossfades, post-tone-mapping `Renderer2D` vector UI, HDR `ACES` + `Bloom` post-processing, 10-stage procedural course progression, 3D skeletal character animation, spatial audio mixing, and persistent cross-session save data (`Aion::FileSystem`).

---

## Showcase Overview & Aion SDK 2.0.1 Features

Block Jumper exercises the public Aion SDK 2.0.1 runtime and tooling end-to-end without depending on private engine internals:

- **Multi-Backend RHI (`Aion::GraphicsAPI`):**
  - **Windows (`_WIN32`):** Defaults to **Vulkan** (`Aion::GraphicsAPI::Vulkan`).
  - **WebAssembly (`__EMSCRIPTEN__`):** Defaults to **WebGL 2** (`Aion::GraphicsAPI::WebGL2`).
  - **Desktop Linux:** Defaults to **OpenGL** (`Aion::GraphicsAPI::OpenGL`) with runtime `--vulkan` and `--opengl` CLI overrides.
- **Offline Asset Cooking (`aion-cooker` & `.aionpkg` v2):** Build-time CMake target (`block_jumper_cook_assets`) and build scripts invoke `aion-cooker` to compile all 70 active `.glb` models into `.aionpkg` v2 packages loaded at runtime via `Aion::AssetLoadingMode::Production`. Generated `.aionpkg` packages remain git-ignored while all third-party `License.txt` and audio license notices are preserved.
- **Instanced Environment Rendering (`Aion::InstancedMesh` & `HierarchicalBatching`):** Repeated static environment decorations (floating island blocks, pine/snow trees, rocks, stones, plants, flowers, and grass/dirt patches) are batched into shared `Aion::InstancedMesh` objects (`InstancingRenderMode::CPUDirect`) with active octree `HierarchicalBatching` spatial frustum culling and clean per-segment `RemoveInstance` swap-remove recycling during endless course progression, while gameplay platforms and hazards remain individual `Aion::Object3D` instances.
- **Smooth Skybox & Lighting Transitions (`Renderer::SetEnvironmentTransition`):** Entering Stage 4+ smoothly crossfades between linearized Grassland (`skybox-day.png`, Stages 1–3) and Alpine Snow (`skybox-morning.png`, Stages 4–10) cubemaps while synchronizing directional sunlight direction/color and calibrated linear ambient fill (`SetIBLEnabled(false)` so `AmbientColor`/`SnowAmbientColor` preserve crisp 3-tone isometric contrast) with zero frame stalls or per-frame cubemap regeneration.
- **HDR Post-Processing (`Aion::PostProcessingConfig`):** Configured with HDR offscreen rendering (`PreferHDR = true`), `ACES` filmic tone mapping, `SRGB` output, and subtle high-threshold `Bloom` (`Threshold = 1.85`, `Intensity = 0.035`) tuned to preserve Block Jumper's crisp colorful arcade palette across Vulkan, OpenGL, and WebGL 2 (`SSAO` disabled to avoid darkening pastel low-poly surfaces).
- **Procedural 10-Stage Progression & Checkpoints:** Endless segment generation scaling across Stages 1–10 (Easy through Precision Gauntlet, Moving Platforms, Saw Hazards, and Ultimate Mastery) with stage checkpoint retry choices (`LevelManager`, `GameScene`).
- **3D Skeletal Animation & Predictive Kinematics:** Camera-relative movement, double-jump trajectories, moving platform carry, hazard AABB collision, and skeletal animation blending (`PlayerController`, `PlayerAnimationController`) plus instanced jump/land/milestone particle bursts (`VisualEffectsSystem`).
- **Post-Tone-Mapping 2D Vector UI & Audio (`Aion::Renderer2D`):** Kenney UI Pack vector panels (`TextureLibrary::LoadSVG`), `KenVector` glyph atlas rendering (`UICanvas2D`, `LoadingScreen`, `GameOverUI`, `OptionsUI`, `TouchControlsUI`) submitted in `Application::OnOverlayRender()` via `Aion::Renderer2D` after 3D tone mapping, and multi-category audio mixing (`Aion::AudioSystem`).
- **Cross-Platform & Browser Save Persistence (`Aion::FileSystem`):** Best distance records, stage checkpoints, and volume preferences persist via `Aion::FileSystem::GetSaveDirectory("BlockJumper")` and `FlushPersistentStorage()` across Windows (`%APPDATA%`), Linux (`$XDG_DATA_HOME` / `~/.local/share`), and WebAssembly (`IDBFS`-backed `/save` IndexedDB mount) so progress survives both page reloads and full browser restarts.

---

## Gameplay & Controls

Traverse an endless series of floating platforms across 10 escalating stages. Falling below the course or hitting a hazard triggers Game Over with instant retry from Stage 1 or your highest reached stage checkpoint.

| Key | Action |
| --- | --- |
| `W` / `Up Arrow` | Move forward relative to camera (diagonal up-right) |
| `S` / `Down Arrow` | Move backward relative to camera (diagonal down-left) |
| `A` / `Left Arrow` | Move left relative to camera (diagonal up-left) |
| `D` / `Right Arrow` | Move right relative to camera (diagonal down-right) |
| `Space` | Jump / Double Jump |
| `O` / `Escape` | Open / Close Options window |
| `R` / `Enter` | Retry from latest reached stage (on Game Over) |
| `1` | Retry from Stage 1 (on Game Over when Stage 2+ unlocked) |

---

## Project Structure

```text
BlockJumper/
├── CMakeLists.txt              # Standalone CMake build consuming AionEngine 2.0.1 + aion-cooker
├── build.bat / build.ps1       # Native Windows build & asset cooking scripts
├── build_web.sh / build_web.ps1# WebAssembly / WebGL 2 build, cooking, & static export scripts
├── README.md                   # Project documentation, build and run guide
├── ROADMAP.md                  # Milestone and feature roadmap
├── ASSET_CREDITS.md            # Third-party asset credits and CC0 / Uppbeat notices
├── assets/                     # Source runtime assets (raw .glb, .png, .svg, .mp3, .ogg + licenses)
│   ├── audio/                  # Background music (MP3 + Uppbeat license) and SFX (OGG)
│   ├── models/                 # Kenney 3D models (GLB + License.txt) cooked to .aionpkg at build time
│   └── textures/               # Equirectangular skyboxes (PNG) and Kenney UI assets (SVG/PNG/TTF)
└── src/                        # Production game source code
    ├── main.cpp                # Entry point, CLI backend parser (--vulkan / --opengl)
    ├── camera/                 # Isometric FollowCamera system
    ├── game/                   # BlockJumperApp, GameScene, LevelManager, SaveManager, ResourcePath
    ├── player/                 # PlayerController, PlayerCollider, PlayerAnimationController
    ├── ui/                     # UICanvas2D, GameOverUI, OptionsUI, TouchControlsUI, LoadingScreen
    └── vfx/                    # InstancedMesh-backed VisualEffectsSystem
```

---

## Prerequisites

### Native Desktop Development (Windows & Linux)
- **Operating System:** Windows 10/11 (64-bit) or Linux (Ubuntu 22.04+, Debian 12+, Fedora 38+, Arch).
- **C++ Compiler:** C++20 compliant compiler (MSVC 2022, GCC 13+, or Clang 16+).
- **Build System:** CMake 3.16 or newer.
- **Graphics:** GPU/driver supporting **Vulkan 1.2+** or **OpenGL 4.5 / 3.3 Core Profile**.
- **Aion Engine SDK 2.0.1:** Pre-built unified `AionSDK` 2.0.1 distribution containing platform libraries/headers, `Common/shaders/` (including `overlay2d.{vert,frag}` and `vulkan/`), and `bin/aion-cooker` (`aion-cooker.exe` on Windows).

### Optional Web Build Development Tools (WebAssembly & WebGL 2)
Required **only** when building the browser export:
- **Emscripten SDK (`emsdk`):** Version **3.1.50 – 3.1.64+**.
- **Ninja:** Required generator for Emscripten builds (`-G Ninja`).
- **Host `aion-cooker` binary:** Located in `<AionSDK>/Linux/bin/aion-cooker` or `<AionSDK>/Windows/bin/aion-cooker.exe` (or overridden via `-DAION_COOKER_EXECUTABLE=<path>`).

---

## Building Block Jumper

Block Jumper supports both **workspace builds** (from the repository root) and **100% standalone builds** (when `games/BlockJumper/` is copied to an independent directory) in both `Debug` and `Release` configurations.

### 1. Native Windows Build (MSVC — Default Backend: Vulkan)

```powershell
# PowerShell (Debug or Release)
.\build.ps1 -BuildConfig Release -SdkPath "C:\AionSDK"

# Command Prompt
build.bat Release --sdk-path "C:\AionSDK"

# Direct CMake
cmake -S . -B build -A x64 -DCMAKE_PREFIX_PATH="C:/AionSDK/Windows"
cmake --build build --config Release
```

### 2. Native Linux Build (GCC or Clang — Default Backend: OpenGL, `--vulkan` Supported)

```bash
# Standalone Release build
cmake -S . -B build-release \
  -DCMAKE_BUILD_TYPE=Release \
  -DAionEngine_DIR="/path/to/AionSDK/Linux/lib/cmake/AionEngine"
cmake --build build-release -j$(nproc)

# Standalone Debug build
cmake -S . -B build-debug \
  -DCMAKE_BUILD_TYPE=Debug \
  -DAionEngine_DIR="/path/to/AionSDK/Linux/lib/cmake/AionEngine"
cmake --build build-debug -j$(nproc)
```

During the build, CMake automatically:
1. Runs `aion-cooker` (`block_jumper_cook_assets`) to cook all active `.glb` models into `<build>/assets/models/.../*.aionpkg`.
2. Stages textures, audio, third-party `License.txt` notices, and all 22 AionSDK 2.0.1 shaders (`Common/shaders/` + `vulkan/`) alongside the executable.

### 3. WebAssembly & WebGL 2 Build

```bash
# Linux / macOS
source ~/emsdk/emsdk_env.sh
./build_web.sh --sdk-path /path/to/AionSDK
```

```powershell
# Windows PowerShell
.\build_web.ps1 -SdkPath "C:\AionSDK"
```

The Web build cooks all `.glb` models into `.aionpkg` packages in a staging directory (excluding raw `.glb` sources from the preloaded `.data` bundle while keeping `License.txt` and audio license files) and exports `index.html`, `BlockJumper.html`, `BlockJumper.js`, `BlockJumper.wasm`, `BlockJumper.data`, and `export_manifest.json` into `build_web/export/` (or `--export-dir`).

Serve locally over HTTP to play in any WebGL 2 browser:
```bash
python3 -m http.server 8080 --directory build_web/export
```

---

## Running & Command-Line Options

### Production Executable (`BlockJumper`)

| Flag | Argument | Description |
| --- | --- | --- |
| `--help`, `-h` | None | Displays command-line usage information and exits. |
| `--vulkan` | None | Forces the Vulkan rendering backend on desktop platforms. |
| `--opengl` | None | Forces the OpenGL rendering backend on desktop platforms. |
| `--assets` | `<path>` | Explicitly sets the runtime asset directory root, bypassing auto-discovery. |

```bash
# Run with default desktop backend (Vulkan on Windows, OpenGL on Linux)
./build-release/BlockJumper

# Run explicitly on Vulkan on Linux
./build-release/BlockJumper --vulkan

# Run explicitly on OpenGL
./build-release/BlockJumper --opengl
```

---

## Troubleshooting & Diagnostics

- **Headless / CI Execution:** On Linux servers without a physical display, launch under `xvfb-run -a`. Both OpenGL (Mesa) and Vulkan (hardware ICD or Lavapipe) are verified under `xvfb-run`.
- **Missing Cooked Assets or Shaders:** Ensure the `block_jumper_cook_assets` CMake target completed and `aion-cooker` is present in `<AionSDK>/<Platform>/bin/`. Check `[ResourcePath]` and `[AssetManager]` startup logs for resolved paths.
- **Corrupt Save Data:** If `block_jumper_save.json` inside the platform save directory (`Aion::FileSystem::GetSaveDirectory("BlockJumper")` or `/save/BlockJumper` in WebGL 2 IndexedDB) contains invalid JSON, `SaveManager` logs a warning and safely restores default settings without crashing.
