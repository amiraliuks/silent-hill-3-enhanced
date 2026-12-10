<div align="center">
  <img src="web/assets/sh3_enhanced_logo.webp" alt="Silent Hill 3 Enhanced" width="820">

  <h1>Silent Hill 3 Enhanced</h1>
  <p>SH3 Enhanced is a project that makes the PC version of <em>Silent Hill 3</em> run properly on modern systems, with widescreen, 60 FPS, controller support, and fixes for long-standing bugs.</p>

  <p>
    <a href="https://github.com/amiraliuks/silent-hill-3-enhanced"><img src="https://camo.githubusercontent.com/7c26cbfdbdf5954e54d5e71792d625a140675afb08604b065c7beb83c1536673/68747470733a2f2f696d672e736869656c64732e696f2f62616467652f5461726765742d7838362d3434343434343f7374796c653d666f722d7468652d6261646765" alt="Target x86"></a>
    <img src="https://img.shields.io/badge/Windows-PC-3766A3?style=for-the-badge&logo=windows&logoColor=white" alt="Windows PC">
    <a href="https://github.com/amiraliuks/silent-hill-3-enhanced/releases"><img src="https://img.shields.io/badge/Download-Latest%20release-7B1E2B?style=for-the-badge" alt="Download latest release"></a>
  </p>

  <p>
    <a href="#features">Features</a> &nbsp; / &nbsp;
    <a href="#achievements">Achievements</a> &nbsp; / &nbsp;
    <a href="#screenshots">Screenshots</a> &nbsp; / &nbsp;
    <a href="#planned-work">Planned work</a> &nbsp; / &nbsp;
    <a href="#installation">Installation</a> &nbsp; / &nbsp;
    <a href="#configuration">Configuration</a> &nbsp; / &nbsp;
    <a href="#build">Build</a> &nbsp; / &nbsp;
    <a href="CONTRIBUTING.md">Contributing</a>
  </p>
</div>

## Features

### Graphics

- Widescreen with a Hor+ field of view, menus and HUD kept at 4:3 in the centre, and gameplay side bars removed.
- Windowed and borderless fullscreen modes, plus configurable output and internal render resolutions.
- Fullscreen pause-menu expansion, a choice of cutscene borders, full-screen pictures at 4:3 or filling the screen, and three FMV display modes, including 16:9 sources.
- Configurable depth-of-field, shadow-map, and status-screen image resolutions.
- Sharper 2× or 4× in-game text from the optional font pack, set with `FontScale`.
- Upscaled title screen, Konami logos, and PC credits, loaded from `SH3 Enhanced Data\Pictures` without changing the game's own files. Turn them off with `UpscaledPictures`.
- Upscaled Princess Heart transformation and UFO ending videos, loaded from `SH3 Enhanced Data\Videos`. Turn them off with `UpscaledVideos`.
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
- Restores Lisa's audio scene from PS2, with her voice, in the hospital. Turn it off with `RestoreLisaVoice`.
- [Achievements](#achievements) from Silent Hill HD Collection, with a popup and an unlock sound.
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
      <td><img src="web/assets/visual-comparisons/16x9-gameplay.webp" alt="Enhanced 16:9 gameplay in the same bathroom" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>Widescreen gameplay</strong></td></tr>
    <tr>
      <td><img src="web/assets/visual-comparisons/widescreen-pause-menu-4x3.webp" alt="Original 4:3 pause menu" width="100%"></td>
      <td><img src="web/assets/visual-comparisons/widescreen-pause-menu-16x9.webp" alt="Expanded widescreen pause menu" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>Widescreen pause menu</strong></td></tr>
    <tr>
      <td><img src="web/assets/visual-comparisons/cutscene-borders.webp" alt="In-engine cutscene with borders" width="100%"></td>
      <td><img src="web/assets/visual-comparisons/no-cutscene-borders.webp" alt="In-engine cutscene with borders removed" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>Cutscene borders</strong></td></tr>
    <tr>
      <td><img src="web/assets/visual-comparisons/default-button-config.webp" alt="Original button configuration screen" width="100%"></td>
      <td><img src="web/assets/visual-comparisons/controller-prompt-styles.webp" alt="Controller prompt styles for PlayStation, Xbox, and Nintendo" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>Controller prompts</strong></td></tr>
    <tr>
      <td><img src="web/assets/visual-comparisons/ps2-exclusive-costumes/default-clothes.webp" alt="Heather in her default outfit" width="100%"></td>
      <td><img src="web/assets/visual-comparisons/ps2-exclusive-costumes.webp" alt="Fourteen restored PS2-exclusive media outlet costumes" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>PS2-exclusive costumes restored to the PC version</strong></td></tr>
    <tr>
      <td><img src="web/assets/visual-comparisons/fmv-4x3.webp" alt="FMV in original 4:3 framing" width="100%"></td>
      <td><img src="web/assets/visual-comparisons/fmv-16x9.webp" alt="FMV using a 16:9 source" width="100%"></td>
    </tr>
    <tr><td colspan="2" align="center"><strong>Widescreen FMVs</strong></td></tr>
  </tbody>
</table>

## Achievements

Adds the 22 *Silent Hill 3* achievements from *Silent Hill HD Collection*. A popup appears when you unlock one, with the Xbox 360 or PlayStation 3 wording and sound.

<table>
  <tr>
    <td><img src="web/assets/visual-comparisons/achievement-popup-xbox360.png" alt="Xbox 360 style popup reading Achievement unlocked: What the Hill Just Happened?" width="100%"></td>
    <td><img src="web/assets/visual-comparisons/achievement-popup-ps3.png" alt="PlayStation 3 style popup reading You have earned a trophy: Where's Luna?" width="100%"></td>
  </tr>
  <tr>
    <td align="center"><strong>Xbox 360</strong></td>
    <td align="center"><strong>PlayStation 3</strong></td>
  </tr>
</table>

<details>
<summary><strong>All 22 achievements</strong></summary>

| Achievement | How to unlock it |
| --- | --- |
| I Guess it's Time to Roll the Credits | Unlock all achievements in SH3. |
| I'm Normal I Promise | Unlock the "Normal" ending. |
| It Was All in Your Head | Unlock the "Possessed" ending. |
| Coolest. Dad. Ever. | Unlock the "UFO" ending. |
| Adrenaline Junkie | Complete SH3 in 3 hours or less. |
| Wall Basher | Acquire the Silencer. |
| There's a New Sheriff in Town | Acquire the Beam Saber. |
| Flame On | Acquire the Flamethrower. |
| What the Hill Just Happened? | Acquire the Gold and Silver pipes. |
| Makes My Head Hurt | Complete SH3 with 2 saves or less. |
| If Looks Could Kill | Unlock the Heather Beam. |
| Where's Luna? | Equip the "Princess Heart" costume. |
| Heather's Got a Gun | Acquire the Unlimited Submachine Gun. |
| Pest Control | Defeat Split Worm in under 2 minutes. |
| Eye For an Eye | Defeat Missionary in under 2 minutes. |
| A Time to Kill | Defeat Leonard in under 3 minutes. |
| Lost Memory | Defeat Memory of Alessa in under 3 minutes. |
| Blasphemy | Defeat God in under 8 minutes. |
| This Isn't an FPS! | Defeat at least 75 enemies by shooting in SH3. |
| They Look like Monsters to You? | Defeat at least 75 enemies by fighting in SH3. |
| Hoarder | Pick up at least 100 items in SH3. |
| Ninja | Receive less than 500 points of damage in one game, in SH3. |

</details>

### Achievement settings

Open the **Achievements** tab in the Configuration Tool. The preview changes as you pick options, so you can see how the popup will look before starting the game.

<p align="center">
  <img src="web/assets/visual-comparisons/achievements-config-tool.png" alt="Achievements tab in the Configuration Tool, with a preview of the popup" width="760">
</p>

| Configuration Tool | `SH3Enhanced.ini` | Options |
| --- | --- | --- |
| Enable achievements | `EnableAchievements` | `true` or `false` |
| Unlock sound | `AchievementSound` | `0` off, `1` Xbox 360, `2` PlayStation 3 |
| Position | `AchievementPosition` | `0` bottom right, `1` bottom left, `2` top right, `3` top left |

Click **Save** and restart the game to apply the changes.

### Achievement files

Everything is kept in `SH3 Enhanced Data\Achievements` in the game folder:

- `Progress.ini` holds your unlocked achievements. Delete it to start over.
- `Icons` holds the achievement pictures. Without them, the popup shows a plain gold disc.
- `Sounds` holds `xbox360` and `playstation3` as `.mp3` or `.wav`. Without them, the popup is silent.

Achievements also count what is already in your save, such as weapons you own. Boss times from an older save are counted when you finish the game.

## Planned work

- Investigate ways to enhance or replace SH3's FMVs, inspired by the FMV Enhancement Pack in [Silent Hill 2: Enhanced Edition](https://enhanced.townofsilenthill.com/SH2/about.htm).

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
    <td><img src="web/assets/visual-comparisons/config-tool.webp" alt="SH3 Enhanced Configuration Tool showing display and performance settings" width="100%"></td>
    <td><img src="web/assets/visual-comparisons/ini-editing.webp" alt="SH3Enhanced.ini open in a text editor" width="100%"></td>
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
| `RestoreLisaVoice` | `true` | Play the hospital film scene with the PS2 sound, including Lisa's voice, from `SH3 Enhanced Data\Videos\huxx.000`. Set to `false` to use the original PC sound. |
| `AnisotropicTextureFiltering` | `true` | Use the highest anisotropy level supported by the device. |
| `FontScale` | `4` | `0` original font, `2` 2× coverage, or `4` 4× coverage from `SH3 Enhanced Data\Fonts\fontdata.sh3f`. If the optional pack is absent, the game keeps its original font. Restart the game after changing it. |
| `DisableMSAAForDoF` | `true` | Prevent multisample requests that can corrupt depth of field. Does not add FXAA. |
| `CutsceneBorders` | `0` | `0` none, `1` top and bottom bars, `2` 4:3 sides, `3` both (as released). Sides only apply on widescreen displays. Replaces `RemoveCutsceneBorders`, which is still read. |
| `FOVFactor` | `1.0` | Gameplay field of view on widescreen displays, from `0.5` (narrower) to `1.5` (wider). Cutscenes, aiming, scripted camera moments and the pause menu keep the game's own view. |
| `FullscreenImages` | `false` | On widescreen displays, `true` fills the screen with full-screen pictures (notes, maps, memos), cropping the top and bottom; `false` shows them at 4:3 with black sides. |
| `UpscaledPictures` | `true` | Show the upscaled title screen, Konami logos, and PC credits; `false` shows the game's original pictures. |
| `UpscaledVideos` | `true` | Play the upscaled videos from `SH3 Enhanced Data\Videos`; `false` plays the game's original videos. |
| `DisableSafeMode` | `true` | Prevent graphics settings from being reset after an abnormal exit. |
| `CpuAffinityMask` | `0` | `0` leaves Windows scheduling unchanged; a nonzero bitmask limits game threads to selected logical processors. |
| `ExceptionHandler` | `true` | Write a timestamped Windows minidump after an unhandled crash. |
| `RegistryRedirect` | `true` | Redirect SH3 install-path reads to the current user's registry key and running game folder. |
| `WhiteBorderFix` | `true` | Remove the extended window edge that can appear bright on Windows 10/11. |
| `FixMutedAudio` | `true` | Clear a persisted Windows audio-session mute when SH3 starts. |
| `FixWishHouse`, `FixEnglishTypos`, `RestoreMissingSewerText` | `true` | Enable the corresponding English text corrections. |
| `UnlockSH2EasterEggs` | `true` | Show the four SH2 references without a completed SH2 save. |
| `EnableAchievements` | `true` | Track achievements and show a popup when one unlocks. |
| `AchievementSound` | `1` | Unlock sound: `0` off, `1` Xbox 360, `2` PlayStation 3. The sounds are read from `SH3 Enhanced Data\Achievements\Sounds`. |
| `AchievementPosition` | `0` | Popup position: `0` bottom right, `1` bottom left, `2` top right, `3` top left. |
| `EnablePS2ExclusiveCostumes` | `true` | Enable the PS2 costume passwords, wardrobe entries, and runtime model patches. Set to `false` to skip all PS2 costume patches. |
| `EnableLogging` | `true` | Write `SH3Enhanced.log` beside `sh3.exe`. |

For example, set `ResolutionX=1920` and `ResolutionY=1080` to request a 1920×1080 output buffer. Set both render-resolution values separately only if you also want to force the internal render size. In exclusive fullscreen, SH3 may switch the display mode to match a forced output size. Windowed and borderless modes avoid that exclusive display-mode switch.

`CpuAffinityMask` applies to the whole game process. Limiting processors is an optional workaround to compare on systems with stutter or freezes; it is not a guaranteed performance improvement.

The text fixes use a temporary patched copy of `data\msg.arc`; the original archive remains unchanged.

## Build

Requirements: Windows, Visual Studio with the **Desktop development with C++** workload, the MSVC v145 toolset, and a Windows SDK.

### Plugin

Open `silent-hill-3-enhanced.slnx` in Visual Studio, select `Release | x86`, and build the solution.

The plugin and its bundled runtime files are written to `build/Win32/Release/`. The main plugin is `SH3Enhanced.asi`.

### Configuration Tool

Build `config-tool/SH3EnhancedConfigTool.slnx` separately, using `Release | x86` for the 32-bit tool.

The executable is written to `build/ConfigTool/Win32/Release/SH3Enhanced Config Tool.exe`.

## Credits

SH3 Enhanced includes or references code, software, assets, and research from these projects:

- [Silent Hill 3 Widescreen Fix](https://github.com/ThirteenAG/WidescreenFixesPack/tree/master/source/SilentHill3.FusionFix): Includes adapted code from the fix by [ThirteenAG](https://github.com/ThirteenAG). The MIT notice is in `third_party/widescreenfixespack/`.
- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader): Loads the plugin beside the game executable.
- [Xidi](https://github.com/samuelgr/Xidi): Bridges XInput controllers to the game's DirectInput interface. Its license is included in `third_party/xidi/`.
- [Discord Game SDK](https://discord.com/developers/docs/game-sdk/sdk-starter-guide): Provides optional Discord Rich Presence.
- [Kenney Input Prompts](https://kenney.nl/assets/input-prompts): CC0 controller button, stick, and d-pad icons.
- [Noto CJK](https://github.com/notofonts/noto-cjk): Japanese, Korean, and Traditional Chinese characters in the optional font pack. The OFL notice is in `third_party/fonts/noto-cjk/`.
- [Silent Hill 3 PC Fix](https://community.pcgamingwiki.com/files/file/1331-silent-hill-3-pc-fix-by-steam006/): Reference for known PC-version issues and fixes.
- [SilentHillDatabase](https://github.com/Polymega/SilentHillDatabase): Memory-address research for the Silent Hill 3 executable.
- [sh3proxy](https://github.com/07151129/sh3proxy): Research on unlocking SH2 references without a cleared SH2 save.

## Disclaimer

This project is unofficial and is not affiliated with or endorsed by Konami. It does not include the game, and you must provide your own copy. Some bundled pictures and models are based on Silent Hill 3 artwork, which belongs to Konami.

This project contains AI-assisted code.

AI-assisted code is reviewed, tested, and refined as part of the development process. The project remains an independent, personal effort focused on learning C++, reverse engineering, and understanding the inner workings of Silent Hill 3.

## Project website

The website source is in [`web/`](web/). Its homepage brings together project features, visual comparisons, installation and configuration guides, FAQs, and these credits.
