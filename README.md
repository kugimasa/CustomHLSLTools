# Custom HLSL Tools

English | [日本語](README_ja.md)

An editor-only plugin for editing the HLSL used by Material **Custom nodes** in an external editor (VS Code / Rider / Visual Studio, etc.).

![Demo](docs/demo.gif)

## Features

- Creating a new shader file
- Opens the shader file in a external editor
- Reusing an existing shader file
- Auto parameter set up
- Auto-recompile on save
- Works with Niagara Custom HLSL Node

## Settings
Edit the settings from `Editor Preferences > Plugins > Custom HLSL Tools`

## Usage

1. Create `<Project>/Shaders/MyFunc.ush` and define a function.
   ```hlsl
     float3 MyFunc(float3 A, float B)
     {
         return A * B;
     }
   ```
2. Restart the editor. The `/Project` virtual path is registered only if `<Project>/Shaders` exists at startup.
3. Add `/Project/MyFunc.ush` to the Custom node's `Include File Paths`, and write `return MyFunc(A, B);` in `Code`.
4. Click **Open Include Files in External Editor** in Details, edit the file, and save.

## Installation

Place this repository at `<Project>/Plugins/CustomHLSLTools`.

## Supported versions

UE 5.8

## License

The code of this plugin is provided under the [MIT License](LICENSE).

Unreal Engine itself is governed by Epic Games' [Unreal Engine EULA](https://www.unrealengine.com/eula).

## Support

Please report bugs and requests via [GitHub Issues](https://github.com/kugimasa/CustomHLSLTools/issues).