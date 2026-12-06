# ZemaxDDEClient

<a id="en"></a>

>**🌐 Documentation available in multiple languages:**
[![EN](https://img.shields.io/badge/%F0%9F%87%AC%F0%9F%87%A7%20EN-blue?style=flat-square)](#en)
[![RU](https://img.shields.io/badge/%F0%9F%87%B7%F0%9F%87%BA%20RU-inactive?style=flat-square)](README.ru.md#ru)

[![Latest Beta](https://img.shields.io/github/v/release/d3m37r4/ZemaxDDEClient?include_prereleases&label=beta&style=flat-square&color=blue)](https://github.com/d3m37r4/ZemaxDDEClient/releases)
[![Windows](https://img.shields.io/badge/platform-Windows-0078d7.svg?style=flat-square)](https://en.wikipedia.org/wiki/Microsoft_Windows)
[![Build Test](https://img.shields.io/github/actions/workflow/status/d3m37r4/ZemaxDDEClient/ci.yml?branch=main&style=flat-square&label=build%20test)](https://github.com/d3m37r4/ZemaxDDEClient/actions/workflows/ci.yml)
[![License](https://img.shields.io/github/license/d3m37r4/ZemaxDDEClient?style=flat-square)](https://github.com/d3m37r4/ZemaxDDEClient/blob/main/LICENSE)

## 📌 About
An application for [Zemax](https://en.wikipedia.org/wiki/Zemax) that enables advanced analysis of optical systems through direct access to their parameters via DDE (Dynamic Data Exchange).

<details>
<summary><b>Working with Zemax via DDE</b></summary>

### What is DDE?
Dynamic Data Exchange (DDE) is a Windows interprocess communication protocol that enables data exchange between applications. Two applications can establish a DDE link:
- **Server** (Zemax in this case) - provides data
- **Client** (your application) - requests and receives data

Zemax implements a DDE server interface, allowing external applications to access optical design data and functionality.

### How ZemaxDDEClient Works
This project is a DDE client that:
1. Establishes DDE connection with Zemax as server
2. Sends data requests (e.g., optical system parameters)
3. Receives and processes responses from Zemax

## Documentation Reference
For complete DDE command reference, see "Chapter 28: ZEMAX EXTENSIONS" in official Zemax documentation.
</details>

## 🔽 Downloads
Pre-built binaries for Windows are available on the [Releases](https://github.com/d3m37r4/ZemaxDDEClient/releases) page.

- [**Release builds**](https://github.com/d3m37r4/ZemaxDDEClient/releases) — stable, tested versions for production use.<br>
- [**Dev builds**](https://github.com/d3m37r4/ZemaxDDEClient/actions) — test builds with new or experimental features not yet included in a release (may be unstable).

> 💡 Each build type includes two variants:<br>
> – **Release** — fully optimized (LTO), console hidden, symbols stripped. Ready for production use,<br>
> – **Debug** — optimized for debugging (`-Og`), visible console with real-time log output (`-DDEBUG_LOG`) and extended DDE message tracing.<br>
> Both variants share the same build number for easy comparison.

## 🏁 Run
You can launch the application in two ways: via Zemax’s **Extensions** menu or by running the executable directly.

### Option 1: Launch via Zemax Extensions
This method integrates the application into Zemax’s Extensions menu for convenient access.
1. Launch **Zemax**
2. Open the Extensions menu (default hotkey `F11`) 
3. From the list, select an executable file named like: `ZemaxDDEClient_*.exe`
> 💡 Zemax scans the `Extend` folder inside its installation directory (typically `C:\Program Files\Zemax\Extend\`) and displays all `.exe` files from it in the **Extensions** menu. To make the application permanently available, place your executable in this folder.

### Option 2: Direct Launch
You can run the executable directly without adding it to Zemax.
1. Launch **Zemax**
2. Run the `ZemaxDDEClient_*.exe` file
3. In the **DDE Status** window, click the **Connect to Zemax** button
4. Select a Zemax window from the list and click **Connect**

## 📦 Prerequisites
- **MSYS2** with MinGW-w64 toolchain (including **Ninja**)
- **CMake** (≥ 3.16)
- **GLFW**: `pacman -S mingw-w64-x86_64-glfw`
- **Zemax** (acts as a DDE server once running)

## 📚 Third-Party Libraries
This project uses the following third-party libraries:
- **[Dear ImGui](https://github.com/ocornut/imgui)** by Omar Cornut — Immediate Mode GUI
- **[ImPlot](https://github.com/epezent/implot)** by Evan Pezent — 2D plotting library for Dear ImGui
- **[Native File Dialog Extended](https://github.com/btzy/nativefiledialog-extended)** by Bernard Teo (based on Michael Labbe's NFD) — Cross-platform file dialogs
- **[ImPlot3D](https://github.com/brenocq/implot3d)** by brenocq — 3D plotting library for Dear ImGui
- **[JSON for Modern C++](https://github.com/nlohmann/json)** by Niels Lohmann — Header-only JSON library
- **[ImGuiNotify](https://github.com/TyomaVader/ImGuiNotify)** by TyomaVader (maintained fork of the archived `patrickcjk/imgui-notify`) — Toast notifications for Dear ImGui

## 🚀 Build Setup
1. Clone the repository:
   ```bash
   git clone --recurse-submodules https://github.com/d3m37r4/ZemaxDDEClient.git
   cd ZemaxDDEClient
   ```
2. Install MSYS2 and dependencies:
   ```bash
   pacman -Syu
   pacman -S mingw-w64-x86_64-toolchain mingw-w64-x86_64-cmake mingw-w64-x86_64-ninja mingw-w64-x86_64-glfw mingw-w64-x86_64-pkg-config git zip
   ```
3. Fetch the submodules (if not cloned with --recurse-submodules):
   ```bash
   git submodule update --init --recursive
   ```

## 🔨 Build
The project uses CMake for reliable builds. For convenience, it is recommended to use the `build.sh` wrapper script.
   ```bash
   # Make the build.sh file executable
   chmod +x build.sh

   # Build the Release version (used by default)
   ./build.sh

   # Build the Debug version (with visible console and DEBUG_LOG enabled)
   ./build.sh debug

   # Build with optimization: -O2
   ./build.sh optimize=1

   # Build with maximum optimization: -O3
   ./build.sh optimize=2

   # Debug build with -O2 optimization (example of combining arguments)
   ./build.sh debug optimize=1

   # Clean the build directory
   ./build.sh clean

   # Build with a fixed timestamp — for stable artifacts in CI and automation
   BUILD_TIMESTAMP=1766073737 ./build.sh release
   ```

Manual build via CMake (if fine-grained control or debugging of the build process is needed):
   ```bash
   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build
   ```

## 🌐 Localization
The interface is available in **English** and **Russian**. Pick the language in **Preferences → Appearance → Language** — `Auto` follows the Windows locale; the switch applies immediately, without a restart.

### How it works
- Each catalog is a flat JSON file in [`src/locales/`](src/locales) where **the English text is the key**: `{"Connect to Zemax": "Подключиться к Zemax"}`. There is no `en.json` — a missing key simply falls back to the English original.
- Catalogs are embedded in the executable as an RCDATA resource and extracted to `%LOCALAPPDATA%\ZemaxDDEClient\locales\` on the first run.
- **Your file is never overwritten**: updates ship new keys through the embedded copy, while user edits in AppData stay untouched.

### Adding a translation
1. Wrap the user-visible string in code with `i18n::tr("English text")`, or `i18n::trFormat("Hello {}", x)` for strings with `{}` placeholders — `std::format(tr(...))` does not compile, because a format string must be a compile-time constant.
2. Add the matching pair to `src/locales/ru.json`. The `{...}` placeholders of the translation must match the key exactly, otherwise the entry is dropped on load.
3. Run `ctest` — the `ShippedCatalog.*` tests fail if a key used by the UI is missing from the shipped catalog.

> 💡 Deliberately left untranslated: log messages, DDE diagnostics, data coming from Zemax, unit suffixes (`mm`, `µm`, `P-V`) and colormap names.

## 📄 License
This project is licensed under the [MIT License](https://github.com/d3m37r4/ZemaxDDEClient/blob/main/LICENSE).

## 🤝 Contribution and support
If you have any thoughts, bug reports, or suggestions to improve the product, please contact me at one of the following places:

[![GitHub Issues](https://img.shields.io/badge/GitHub-Issues-blue?logo=github&style=flat-square)](https://github.com/d3m37r4/ZemaxDDEClient/issues)  
[![GitHub Discussions](https://img.shields.io/badge/GitHub-Discussions-blue?logo=github&style=flat-square)](https://github.com/d3m37r4/ZemaxDDEClient/discussions)  
[![Telegram](https://img.shields.io/badge/Telegram-dmitry__isakow-blue?logo=telegram&style=flat-square)](https://t.me/dmitry_isakow)

You can also submit a [pull request](https://github.com/d3m37r4/ZemaxDDEClient/pulls).
