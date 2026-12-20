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

- Enter a shader name and press the "Create" button.
- Open the file in an external editor with "Open Include Files in External Editor".
- Set up the shader parameters with "Set Up Node from Include File".
- To use an existing shader, select it with "Existing Shader File".

## Installation

Place this repository at `<Project>/Plugins/CustomHLSLTools`.

Prebuilt Win64 binaries are also available from [Releases](https://github.com/kugimasa/CustomHLSLTools/releases).

## Supported versions

UE 5.8 - 5.9

## License

The code of this plugin is provided under the [MIT License](LICENSE).

Unreal Engine itself is governed by Epic Games' [Unreal Engine EULA](https://www.unrealengine.com/eula).

## Support

Please report bugs and requests via [GitHub Issues](https://github.com/kugimasa/CustomHLSLTools/issues).