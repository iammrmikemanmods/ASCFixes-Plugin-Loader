# ACSFixes

**Assassin's Creed Syndicate · Windows x64 · DX11 · v0.1.0**

ACSFixes loads native plugins from a dedicated folder and gives them an in-game menu, a console and access to DX11 frame callbacks. The included diagnostics plugin shows the current resolution and frame counter. This preview focuses on the loader. Gameplay changes are still being evaluated.

Inspired by [NameTaken3125's ACUFixes](https://github.com/NameTaken3125/ACUFixes) for Assassin's Creed Unity. Syndicate plugins use the [ACSPluginStart API](include/ACSPlugin.h). Unity plugins need a source port.

## Supported build

This preview has been tested on one Windows x64 game build. The bootstrap checks the SHA-256 of `ACS.exe` before starting the loader. Use `Get-FileHash .\ACS.exe` in PowerShell to compare your copy.

```text
A2E6CA1504D172CA87F500D1D6CB1DE97A2F6687F7CE77F661DCE95E90C54E0E
```

A different digest leaves plugins inactive. The overlay requires a compatible D3D11.1 context. Another overlay that owns the DXGI Present entry may prevent startup.

## Build

Use Visual Studio C++ Build Tools with the x64 toolchain and Windows SDK. Install PowerShell 7 on PATH to run the test suite. From the repository root, run one of these commands.

| Command | Result |
| --- | --- |
| `build.cmd` | Full build and seven offline host scenarios |
| `build.cmd build-only` | Build the files under `release` |
| `build.cmd tests` | Test the existing staged build |
| `build.cmd quick` | Reuse an existing ImGui library, rebuild the project and run tests |

The tests exercise the hardware and WARP drivers. They use a synthetic host and a separate test bootstrap. Only files under `release` belong in a game installation.

## Installation

Close the game and back up your saves. Check for an existing `version.dll` before copying anything. Two loaders cannot occupy that filename together.

For a fresh installation, run the following from PowerShell in the repository root. Replace the sample path with the folder containing `ACS.exe`. The installer checks the executable, refuses overwrites and verifies each copy.

```powershell
$game = 'C:\Games\Syndicate'
.\tools\Install.ps1 -Game $game -CheckOnly
.\tools\Install.ps1 -Game $game
```

Alternatively, copy the contents of `release` beside `ACS.exe`, preserving the folder structure.

| Relative path | Purpose |
| --- | --- |
| `version.dll` | Starts the loader for the supported game build |
| `ACSFixes/ACSFixes-PluginLoader.dll` | Plugin manager, overlay and console |
| `ACSFixes/plugins/ACSFixes.dll` | Optional diagnostics plugin |
| `ACSFixes/loader.ini` | Startup options and hotkeys |
| `ACSFixes/ImGui-LICENSE.txt` | Dear ImGui licence |

## In game

- Press **Insert** to open the menu. Expand **ACSFixes.dll** to see the frame counter. Press **Insert** again to close it.
- Use **Main Tab** to refresh the plugin list or load available plugins. Only plugins that explicitly support unloading can unload in place.
- Use **Extra** to change hotkeys, font size or the startup indicator and save the configuration.
- Press **OEM 3** or use the Console button. Available commands are `HELP`, `HISTORY`, `CLEAR`, `PLUGINS`, `RESCAN` and `LOAD`.

Use only trusted plugins. Native code runs inside the game. An open menu does not guarantee that gameplay input is paused.

## Troubleshooting and removal

Check `ACSFixes/bootstrap.log` first, then `ACSFixes/ACSFixes-PluginLoader.log`. Set `SafeMode=1` under `[Loader]` to keep the menu without loading plugins. A sibling file named `Example.dll.disabled` excludes that plugin. If a startup marker such as `Example.dll.starting` remains after an interrupted launch, review the log before retrying.

To disable ACSFixes completely, close the game and rename the supplied `version.dll` to `version.dll.off`. To uninstall, remove only the files you installed and retain any settings or third-party plugins you want to keep.

## Development and credits

Read the [plugin guide](docs/PLUGINS.md) and [example plugin](src/plugin/ACSFixes.cpp). The [target descriptor](src/target.hpp) identifies the supported executable.

This independent, AI-assisted project follows the ACUFixes plugin workflow. It includes [Dear ImGui](https://github.com/ocornut/imgui) with its [MIT licence](vendor/imgui/LICENSE.txt). No game files are included.
