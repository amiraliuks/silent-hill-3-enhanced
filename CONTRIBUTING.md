# Contributing

Contributions are very welcome. Build instructions are in the [README](README.md#build).

## Submitting a change

- Test features and fixes in the game before submitting them. Describe what the change does and how you tested it, including the game version and relevant settings.
- Include screenshots or a short video for visual, interface, or animation changes. Explain what the viewer should be looking at.
- Keep code consistent with the project's existing structure, naming, and style. Update the README or configuration notes when a change affects users.
- Disclose any AI-assisted code, writing, or assets. Explain what was AI-generated and confirm that a human reviewed it, understands what it does, and tested it. Undisclosed or unreviewed AI content will not be accepted.

## Project layout

- `src/dllmain.cpp` initializes the plugin and installs patch modules.
- `src/startup/` coordinates system, content, graphics, controller, and diagnostic startup phases. Early hooks remain in `DllMain`.
- `src/patches/` contains the individual game patches.
- `SH3Enhanced.ini` documents plugin settings.
- `config-tool/` contains the Windows Configuration Tool.
- `docs/DATABASE.md` indexes executable locations and research references.
- `docs/reverse-engineering.md` records executable findings and unverified behavior.
- `third_party/` contains the Discord Game SDK, Xidi, selected Kenney controller prompts, and third-party license notices. Builds and installs collect the notices in `SH3 Enhanced Data/Licenses/`.
- `tools/BuildControllerIconAtlas.ps1` regenerates the embedded controller prompt atlas.
- `web/` contains the static project website.

The Discord Rich Presence implementation uses the 32-bit Game SDK and reports the current area. Discord must be running and Rich Presence must be enabled for the application in the Discord Developer Portal. The SDK is archived, and its successor does not support the game's 32-bit process.
