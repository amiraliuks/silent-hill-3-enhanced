<div align="center">
  <img src="web/assets/sh3_enhanced_logo.png" alt="Silent Hill 3 Enhanced" width="820">

  <h1>Silent Hill 3 Enhanced</h1>
  <p>SH3 Enhanced is a project that makes the PC version of <em>Silent Hill 3</em> run properly on modern systems, with widescreen, 60 FPS, controller support, and fixes for long-standing bugs.</p>

  <p>
    <a href="https://github.com/amiraliuks/silent-hill-3-enhanced"><img src="https://camo.githubusercontent.com/7c26cbfdbdf5954e54d5e71792d625a140675afb08604b065c7beb83c1536673/68747470733a2f2f696d672e736869656c64732e696f2f62616467652f5461726765742d7838362d3434343434343f7374796c653d666f722d7468652d6261646765" alt="Target x86"></a>
    <img src="https://img.shields.io/badge/Windows-PC-3766A3?style=for-the-badge&logo=windows&logoColor=white" alt="Windows PC">
    <a href="https://github.com/amiraliuks/silent-hill-3-enhanced/releases"><img src="https://img.shields.io/badge/Download-Latest%20release-7B1E2B?style=for-the-badge" alt="Download latest release"></a>
  </p>

  <p>
    <a href="#features">Features</a> &nbsp; / &nbsp;
    <a href="#screenshots">Screenshots</a> &nbsp; / &nbsp;
    <a href="#planned-work">Planned work</a> &nbsp; / &nbsp;
    <a href="#installation">Installation</a> &nbsp; / &nbsp;
    <a href="#configuration">Configuration</a> &nbsp; / &nbsp;
    <a href="#build">Build</a> &nbsp; / &nbsp;
    <a href="#project-layout">Project layout</a>
  </p>
</div>

## Features

### Graphics

- Widescreen aspect-ratio and field-of-view correction, with gameplay side bars removed.
- Windowed and borderless fullscreen modes, plus configurable output and internal render resolutions.
- Fullscreen pause-menu expansion, plus cutscene border removal and three FMV display modes, including 16:9 sources.
- Configurable depth-of-field, shadow-map, and status-screen image resolutions.
- Highest supported anisotropic filtering and adjustable fog complexity.
- MSAA request suppression to prevent depth-of-field corruption; no post-processing injector is used.
- `InventoryRes` adjusts one pause-menu quad's horizontal bounds. It does not upscale textures. Its default value is `1024`, which can cause a translucent rectangle in the Status preview; set it to `0` to keep the game's default dimensions.

### Controls

- XInput controller support through the bundled 32-bit Xidi-to-DirectInput bridge.
- Kenney controller prompts for generic, Xbox, PlayStation, and Nintendo layouts. Keyboard bindings remain text.

### Performance and stability

- 30 FPS, 60 FPS, and unlocked timing modes, with a 30 FPS cap for the hospital mirror storeroom when using 60 FPS mode.
- Options-menu freeze fix, safe-mode reset prevention, Windows audio-session mute recovery, and a Windows 10/11 bright-border fix.
- Optional CPU affinity mask and crash minidumps.

### Content

- English typo corrections, restored sewer wine-rack text, and the “Hope House” to “Wish House” correction.
- Unlocks the four Silent Hill 2 references without requiring a cleared SH2 save.
- Restores the fourteen PS2-exclusive media outlet costumes, including their passwords and wardrobe entries. The runtime extension can be disabled with `EnablePS2ExclusiveCostumes`.
- Redirects SH3 registry paths to the folder containing the running game.

The features above have been implemented; some graphics behavior and compatibility still depend on the game executable and display setup. The experimental `InventoryRes` behavior is called out separately because it has a known visual artifact.

## Screenshots

<table>
  <thead>
    <tr><th align="center">Original game</th><th align="center">SH3 Enhanced</th></tr>
  </thead>
  <tbody>
    <tr>
      <td><img src="web/assets/visual-comparisons/4x3-gameplay.webp" alt="Original 4:3 gameplay in the bathroom" width="100%"></td>
      <td><img src="web/assets/visual-comparisons/16x9-gameplay.png" alt="Enhanced 16:9 gameplay in the same bathroom" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>Widescreen gameplay</strong></td></tr>
    <tr>
      <td><img src="web/assets/visual-comparisons/widescreen-pause-menu-4x3.png" alt="Original 4:3 pause menu" width="100%"></td>
      <td><img src="web/assets/visual-comparisons/widescreen-pause-menu-16x9.png" alt="Expanded widescreen pause menu" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>Widescreen pause menu</strong></td></tr>
    <tr>
      <td><img src="web/assets/visual-comparisons/cutscene-borders.png" alt="In-engine cutscene with borders" width="100%"></td>
      <td><img src="web/assets/visual-comparisons/no-cutscene-borders.png" alt="In-engine cutscene with borders removed" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>Cutscene borders</strong></td></tr>
    <tr>
      <td><img src="web/assets/visual-comparisons/default-button-config.png" alt="Original button configuration screen" width="100%"></td>
      <td><img src="web/assets/visual-comparisons/controller-prompt-styles.gif" alt="Controller prompt styles for PlayStation, Xbox, and Nintendo" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>Controller prompts</strong></td></tr>
    <tr>
      <td><img src="web/assets/visual-comparisons/ps2-exclusive-costumes/default-clothes.png" alt="Heather in her default outfit" width="100%"></td>
      <td><img src="web/assets/visual-comparisons/ps2-exclusive-costumes.gif" alt="Fourteen restored PS2-exclusive media outlet costumes" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>PS2-exclusive costumes restored to the PC version</strong></td></tr>
    <tr>
      <td><img src="web/assets/visual-comparisons/fmv-4x3.png" alt="FMV in original 4:3 framing" width="100%"></td>
      <td><img src="web/assets/visual-comparisons/fmv-16x9.png" alt="FMV using a 16:9 source" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>Widescreen FMVs</strong></td></tr>
  </tbody>
</table>

## Planned work

- Upscale the title/splash artwork and establish a reversible replacement workflow. (`data/pic/sy/sys_title.tex` (512×512); the opening movie is a separate asset)
- Identify and assess the inventory backdrop and item atlases. The known item atlases are already 1024×1024.
- Add a safe way to load custom picture replacements, including files stored in `pic.arc`, without editing original game files.
- Investigate ways to enhance or replace SH3's FMVs, inspired by the FMV Enhancement Pack in [Silent Hill 2: Enhanced Edition](https://enhanced.townofsilenthill.com/SH2/about.htm).
- Research and implement an optional local achievement system inspired by Silent Hill HD Collection's SH3 achievements.
- Leave audio restoration for later: investigate missing dialogue, optional beta sounds, and the `PulseEvent` synchronization issue.

## Installation

1. Use a legitimate copy of the Windows PC release of *Silent Hill 3*.
2. Download the latest [SH3 Enhanced release](https://github.com/amiraliuks/silent-hill-3-enhanced/releases).
3. Extract the release files into your Silent Hill 3 folder, beside `sh3.exe`.
4. Optionally run `SH3Enhanced Config Tool.exe` to edit the patch settings. It can save the configuration beside `sh3.exe` and launch the game.
5. Start the game. If a feature does not load, check `SH3Enhanced.log` beside `sh3.exe`.

The supported game executable has CRC32 `372AE792`; other versions may not match the patch signatures.

## Configuration

Use the **SH3 Enhanced Configuration Tool** or edit `SH3Enhanced.ini` directly. The tool can save settings beside a selected `sh3.exe` and launch the game; it does not install the ASI plugin or loader. Settings apply after restarting the game.

<table>
  <tr>
    <th>Configuration Tool</th>
    <th>Direct INI editing</th>
  </tr>
  <tr>
    <td><img src="web/assets/visual-comparisons/config-tool.png" alt="SH3 Enhanced Configuration Tool showing display and performance settings" width="100%"></td>
    <td><img src="web/assets/visual-comparisons/ini-editing.png" alt="SH3Enhanced.ini open in a text editor" width="100%"></td>
  </tr>
</table>

Edit `SH3Enhanced.ini` in the game folder. These are the settings most users may want to change:

| Setting | Default | Description |
| --- | --- | --- |
| `ResolutionX`, `ResolutionY` | `0, 0` | Output/backbuffer size. `0, 0` follows the desktop; set both to request a size. |
| `RenderResolutionX`, `RenderResolutionY` | `0, 0` | Internal 3D render-target size, independent of output size. `0, 0` leaves it under game control. |
| `WindowMode` | `0` | `0` fullscreen, `1` windowed, `2` borderless fullscreen. |
| `WindowedWidth`, `WindowedHeight` | `1280, 720` | Window client size when `WindowMode=1` and no output size is forced. |
| `FullscreenPauseMenu` | `true` | Expand the pause screen to widescreen. |
| `FMVWidescreenMode` | `2` | `0` original 4:3 framing, `1` crop to fill widescreen, `2` use 16:9 video sources. |
| `DOFRes` | `1024` | Depth-of-field/otherworld-corrosion target resolution; `0` uses the game default. Maximum `4096`. |
| `ShadowsRes` | `1024` | Dynamic shadow-map resolution; `0` uses the game default. Maximum `4096`. |
| `InventoryRes` | `1024` | Experimental horizontal bounds for one pause-menu quad, not texture resolution. Set to `0` to keep the game's default dimensions. Maximum `1024`. |
| `StatusScreenRes` | `1024` | Status-screen image resolution; `0` uses the game default. Maximum `4096`. |
| `FogComplexity` | `75` | Fog detail coefficient; `25` is the executable default and `0` leaves the game unchanged. |
| `FrameRateMode` | `60` | `0` unlocked, `30`, or `60` FPS timing. |
| `MirrorRoomFix` | `true` | Temporarily cap the mirror storeroom at 30 FPS. Requires `FrameRateMode=60`. |
| `ReplaceButtonText` | `3` | Controller prompts: `0` game labels, `1` generic, `2` Xbox, `3` PlayStation, `4` Nintendo. |
| `EnableRichPresence` | `true` | Enable Discord Rich Presence. Set to `false` to skip loading its optional Game SDK. |
| `EnableAudioEnhancementPack` | `true` | Load the installed PS2 audio replacements. Set to `false` to use the original PC audio; restart the game after changing it. |
| `AnisotropicTextureFiltering` | `true` | Use the highest anisotropy level supported by the device. |
| `FontScale` | `4` | `0` original font, `2` 2× coverage, or `4` 4× coverage from `SH3 Enhanced Data\Fonts\fontdata.sh3f`. If the optional pack is absent, the game keeps its original font. Restart the game after changing it. |
| `DisableMSAAForDoF` | `true` | Prevent multisample requests that can corrupt depth of field. Does not add FXAA. |
| `RemoveCutsceneBorders` | `true` | Remove the borders added to in-engine cutscenes. |
| `DisableSafeMode` | `true` | Prevent graphics settings from being reset after an abnormal exit. |
| `CpuAffinityMask` | `0` | `0` leaves Windows scheduling unchanged; a nonzero bitmask limits game threads to selected logical processors. |
| `ExceptionHandler` | `true` | Write a timestamped Windows minidump after an unhandled crash. |
| `RegistryRedirect` | `true` | Redirect SH3 install-path reads to the current user's registry key and running game folder. |
| `WhiteBorderFix` | `true` | Remove the extended window edge that can appear bright on Windows 10/11. |
| `FixMutedAudio` | `true` | Clear a persisted Windows audio-session mute when SH3 starts. |
| `FixWishHouse`, `FixEnglishTypos`, `RestoreMissingSewerText` | `true` | Enable the corresponding English text corrections. |
| `UnlockSH2EasterEggs` | `true` | Show the four SH2 references without a completed SH2 save. |
| `EnablePS2ExclusiveCostumes` | `true` | Enable the PS2 costume passwords, wardrobe entries, and runtime model patches. Set to `false` to skip all PS2 costume patches. |
| `EnableLogging` | `true` | Write `SH3Enhanced.log` beside `sh3.exe`. |

For example, set `ResolutionX=1920` and `ResolutionY=1080` to request a 1920×1080 output buffer. Set both render-resolution values separately only if you also want to force the internal render size. In exclusive fullscreen, SH3 may switch the display mode to match a forced output size. Windowed and borderless modes avoid that exclusive display-mode switch.

`CpuAffinityMask` applies to the whole game process. Limiting processors is an optional workaround to compare on systems with stutter or freezes; it is not a guaranteed performance improvement.

The text fixes use a temporary patched copy of `data\msg.arc`; the original archive remains unchanged.

## Build

Requirements: Windows, Visual Studio with the **Desktop development with C++** workload, the MSVC v145 toolset, and a Windows SDK.

### Plugin

Open `silent-hill-3-enhanced.slnx` in Visual Studio, select `Release | Win32`, and build the solution.

The plugin and its bundled runtime files are written to `build/Win32/Release/`. The main plugin is `SH3Enhanced.asi`.

### Configuration Tool

Build `config-tool/SH3EnhancedConfigTool.slnx` separately, also using `Release | Win32`.

The executable is written to `build/ConfigTool/Win32/Release/SH3Enhanced Config Tool.exe`.

## Project layout

- `src/dllmain.cpp` initializes the plugin and installs patch modules.
- `src/startup/` coordinates system, content, graphics, controller, and diagnostic startup phases; early hooks remain in `DllMain`.
- `src/patches/` contains the individual game patches.
- `SH3Enhanced.ini` documents plugin settings.
- `config-tool/` contains the Windows Configuration Tool.
- `docs/DATABASE.md` indexes executable locations and research references.
- `docs/reverse-engineering.md` records executable findings and unverified behavior.
- `third_party/` contains the Discord Game SDK, Xidi, selected Kenney controller prompts, and third-party license notices. Builds and installs collect the notices in `SH3 Enhanced Data/Licenses/`.
- `tools/BuildControllerIconAtlas.ps1` regenerates the embedded controller prompt atlas.
- `web/` contains the static project website.

The Discord Rich Presence implementation uses the 32-bit Game SDK and reports the current area. Discord must be running and Rich Presence must be enabled for the application in the Discord Developer Portal. The SDK is archived, and its successor does not support the game's 32-bit process.

## Credits

SH3 Enhanced includes or references code, software, assets, and research from these projects:

- [Silent Hill 3 Widescreen Fix](https://github.com/ThirteenAG/WidescreenFixesPack/tree/master/source/SilentHill3.FusionFix): Includes adapted code from the fix by [ThirteenAG](https://github.com/ThirteenAG). The MIT notice is in `third_party/widescreenfixespack/`.
- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader): Loads the plugin beside the game executable.
- [Xidi](https://github.com/samuelgr/Xidi): Bridges XInput controllers to the game's DirectInput interface. Its license is included in `third_party/xidi/`.
- [Discord Game SDK](https://discord.com/developers/docs/game-sdk/sdk-starter-guide): Provides optional Discord Rich Presence.
- [Kenney Input Prompts](https://kenney.nl/assets/input-prompts): CC0 controller button, stick, and d-pad icons.
- [Silent Hill 3 PC Fix](https://community.pcgamingwiki.com/files/file/1331-silent-hill-3-pc-fix-by-steam006/): Reference for known PC-version issues and fixes.
- [SilentHillDatabase](https://github.com/Polymega/SilentHillDatabase): Memory-address research for the Silent Hill 3 executable.
- [sh3proxy](https://github.com/07151129/sh3proxy): Research on unlocking SH2 references without a cleared SH2 save.

## Disclaimer

This project is unofficial and is not affiliated with or endorsed by Konami. It contains no game data, music, video, or other Silent Hill 3 assets. You must provide your own copy of the game.

This project contains AI-assisted code.

AI-assisted code is reviewed, tested, and refined as part of the development process. The project remains an independent, personal effort focused on learning C++, reverse engineering, and understanding the inner workings of Silent Hill 3.

## Project website

The website source is in [`web/`](web/). Its homepage brings together project features, visual comparisons, installation and configuration guides, FAQs, and these credits.
