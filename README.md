# Custom HLSL Tools

English | [日本語](README_ja.md)

An editor-only plugin for editing the HLSL used by Material **Custom nodes** in an external editor (VS Code / Rider / Visual Studio, etc.).

![Demo](docs/demo.gif)

## Features

- **Open Include Files in External Editor** button
  Added to the Custom node's Details panel. Opens the `.ush` / `.usf` files listed in `Include File Paths` in your external editor.
- **Create shader file** (Custom node's Details panel)
  Enter a name such as `MyFunc` (sub folders like `Sub/MyFunc` are allowed) and click **Create**. `<Project>/Shaders/MyFunc.ush` is generated with a function built from the node's inputs and output type, and the node's `Include File Paths`, `Code` and `Description` are set up to call it. HLSL already written in `Code` becomes the body of the function (an empty `Code` gives a skeleton). Parameters take the types of the connected values, and `Parameters`, texture samplers and `Additional Outputs` are passed as arguments when needed. Existing files are never overwritten, and `<Project>/Shaders` is created and mapped as `/Project` without restarting the editor.
  Until a shader file is attached, only **Create** is shown. Afterwards the **Shader File** field lets you rename the file: the file, the function inside it, `Include File Paths`, `Code` and `Description` are updated together.
- **Use an existing shader file**
  The **Existing Shader File** drop down lists the `.ush` files in `<Project>/Shaders` (shown only when there are any). Picking one sets up the node from its function signature; on a node that already has a file, it replaces the current `Include File Paths` entry.
- **Set Up Node from Include File** button
  Reads the function signature of the first file in `Include File Paths` and sets `Inputs`, `Output Type` and `Code` from it. Inputs that keep their name stay connected. Supported return types: `float` / `float2` / `float3` / `float4` / `FMaterialAttributes` (`out` / `inout` parameters must match `Additional Outputs`). `Parameters` and texture sampler arguments are passed through instead of becoming inputs.
- **Auto-recompile on save**
  Watches `<Project>/Shaders` and the `Shaders` folders of enabled non-Engine plugins. When a `.ush` / `.usf` file is saved, loaded materials that include files from that folder are recompiled.
- **Niagara Custom Hlsl nodes** (when the Niagara plugin is enabled)
  The Details of a Niagara Custom Hlsl node get the same helpers: **Open Include Files in External Editor**, **Create Inline**, **Create Function**, the **Shader File** name (rename), the **Existing Shader File** drop down and **Set Up Node from Shader File**. They apply to nodes whose code is a function body, not to dynamic input expressions. Saving a `.ush` updates the nodes that use it and requests a compile of the Niagara systems that are affected. This works for CPU and GPU simulations. There are two types of shader files. The **Type** row under the shader file name shows which one the node uses, and **Convert to Inline** / **Convert to Function** rewrites the file as the other type (a file that holds a single function and nothing else can be converted):
  - **Inline files** (**Create Inline**): the file holds the body of the node, written the way Niagara reads it, so Niagara variables (`Particles.Velocity`, `Engine.DeltaTime`, `Module.X`, ...) and data interface pins can be used as they are. The first line is the comment `// CustomHLSLTools: Niagara inline`. The arguments of the function are the pins of the node (`in` arguments are inputs, `out` arguments are outputs; supported types: `float`, `float2`, `float3`, `float4`, `int`, `bool`) and its body is copied into the node whenever the file is saved. A Parameter Map input and output are added if the body uses a Niagara variable. Pins that were created from the file are removed when the argument is removed; pins you added by hand, such as data interface pins, are left alone. Compile errors are reported with the file name and the line in the file (`/Project/MyNode.ush:7`).
    ```hlsl
    // CustomHLSLTools: Niagara inline
    void Swirl(float Strength, out float Speed)
    {
        Particles.Velocity += cross(float3(0, 0, 1), Particles.Position) * Strength * Engine.DeltaTime;
        Speed = length(Particles.Velocity);
    }
    ```
    `Module.X` variables have to be declared in the module first (for example with a Map Get node); Niagara does not create module inputs from the code of a Custom Hlsl node.
    Data interfaces: add the data interface pin to the node by hand, name it, and connect it (for example to a Map Get node); an unconnected data interface pin fails to compile with `Incorrect number of outputs`. On the CPU, the arguments of a data interface function such as `SampleCurve` have to be literals (`Curve.SampleCurve(0.5, Value)`); passing a variable that comes from an input pin fails with `out/inout parameters must be lvalues`. On the GPU both forms compile. These are limits of Niagara, not of this plugin.
  - **Function files** (**Create Function**): a plain HLSL function that the node includes through `Virtual Include File Paths` and calls. Niagara only translates the code of the node itself, so a Niagara variable cannot be written inside the function. Instead, name an argument after the variable, with the dots written as underscores, and the node setup binds it (`Particles_Velocity` is `Particles.Velocity`, `Engine_DeltaTime` is `Engine.DeltaTime`; `__` stands for an underscore in the variable's name). Bindable namespaces: `Particles`, `Emitter`, `System`, `Engine`, `Module`, `User`, `Transient`, `Local`. Other arguments become pins, and a return value becomes the output `Result`.
    ```hlsl
    void Swirl(float3 Particles_Position, inout float3 Particles_Velocity, float Engine_DeltaTime, float Strength)
    {
        Particles_Velocity += cross(float3(0, 0, 1), Particles_Position) * Strength * Engine_DeltaTime;
    }
    ```
- **Settings** (`Editor Preferences > Plugins > Custom HLSL Tools`)
  How to launch the external editor (Source Code Accessor / OS file association / custom command), auto-recompile ON/OFF, and the delay before recompiling.
  If you choose `Source Code Accessor`, the editor selected in `Editor Preferences > General > Source Code` is used. With VS Code, if the project's `.code-workspace` file does not exist, only the file is opened (with the custom command if one is set, otherwise with the OS file association), so that VS Code does not create an empty workspace document.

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

## How it works / Limitations

- The content hash of include files is part of the material's shader map ID, so recompiling after `FlushShaderFileCache()` picks up the changes.
- Virtual paths are resolved with `GetShaderSourceFilePath()`, so only the `.ush` / `.usf` extensions are valid.
- A material is recompiled if it includes a file under a watched folder where a change occurred. Changes to files that are further included from a `.ush` are also detected, but a change to a different file in the same folder may also trigger a recompile.
- Material instances are updated when their parent material is recompiled.

## Supported versions

UE 5.8

## License

The code of this plugin is provided under the [MIT License](LICENSE).

Unreal Engine itself is governed by Epic Games' [Unreal Engine EULA](https://www.unrealengine.com/eula).

## Support

Please report bugs and requests via [GitHub Issues](https://github.com/kugimasa/CustomHLSLTools/issues).
