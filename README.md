<div align="center">

# Dead Island 2 Asset Patcher
**Custom meshes, textures and material instances for Dead Island 2 using cooked data made with the stock Unreal Engine 4.25 editor.**

[What Works](#what-works) •
[Quick Start](#quick-start) •
[Meshes](#meshes) •
[Materials](#materials-and-textures) •
[Troubleshooting](#troubleshooting) •
[Format Notes](#format-notes) •
[Building](#building)

</div>

---

The game runs on a version of UE4.25 that Dambuster Studios changed and it stores some assets differently from the stock engine, so a mod cooked with the normal editor won't work as it is.

That's why I made this. Besides, I wanted to know what's so "different" about this game lol

## What Works
| Asset Class                                                                        | Patcher                                          | Status In-Game                                                       |
| ---------------------------------------------------------------------------------- | ------------------------------------------------ | -------------------------------------------------------------------- |
| SkeletalMesh                                                                       | Converted                                        | Works, probably the main highlight of the tool lol                   |
| Texture2D                                                                          | Passed through, it's already in the right format | Works                                                                |
| MaterialInstance                                                                   | Passed through if it has no shaders of its own   | Works with custom textures *(Don't touch the switches or overrides)* |
| StaticMesh                                                                         | Converted, including `.ubulk` and collision      | Should work but it's currently untested                              |
| Anything Else (Materials, Skeletons, Animations, Physics Assets, Blueprints, etc.) | Refused                                          | -                                                                    |

Currently Unsupported:
- New master materials. *(Their shaders have to be compiled with the developers' modified version of the engine's renderer)*
- Gore and dismemberment on custom characters.
- Cloth simulation. *(Haven't looked into it)*

## Requirements
| What                                                                           | Why                                                                                                       |
| ------------------------------------------------------------------------------ | --------------------------------------------------------------------------------------------------------- |
| [The Game](https://store.steampowered.com/app/934700/Dead_Island_2/)           | Duh. The patcher only reads its list of packages and doesn't modify anything                              |
| [Unreal Engine 4.25](https://github.com/EpicGames/UnrealEngine/tree/4.25)      | To import and cook your assets, obviously. The mods I made were cooked with Epic's 4.25Plus branch though |
| [retoc](https://github.com/trumank/retoc/releases)                             | To pack the mods into the game's archive format, which is the one from 4.27 for some reason               |
| [UniversalSigPatcher](https://github.com/rm-NoobInCoding/UniversalSigBypasser) | To be able to load the custom archives into the game                                                      |

## Quick Start
### 1. Set Up the Project
Create a project called **`DeadIsland`** so that your cooked files end up in `DeadIsland\Content`, like in the game.
### 2. Put Your Assets in the Right Places
A mod replaces an asset by having the same path. `/Game/` is the project's `Content` folder:
| To                | Where to Place                                                                               |
| ----------------- | -------------------------------------------------------------------------------------------- |
| Replace something | Exactly the game's path (Example: `/Game/DI2/Art/Characters/Players/MaleRogue/SK_MaleRogue`) |
| Add something new | Any path (Example: `/Game/DI2/Art/Characters/Dody/T2Garrett/...`)                            |

### 3. Cook It
Cook for `WindowsNoEditor`, then copy ***only your mod's files*** into a folder named after the mod. The name has to end in `_P` so it loads after the game's own files. Example:
```
pakchunk99-DodylectableModificationsGarrett_99_P
└── DeadIsland
    └── Content
        └── DI2
            └── Art
                └── ... <- Your .uasset, .uexp and .ubulk files
```
> [!IMPORTANT]
> Leave out every stand-in / dummy asset you made for one of the game's own assets: skeletons, physics assets, master materials, etc. See [Dummy Materials](#1-make-a-dummy-of-the-parent-material).
>
> If you're using PrimaryAssetLabel or the Enable ChunkID Assignments experimental option, you might as well skip this part because you already know what you're doing.

### 4. Patch It
Drag the mod's folder onto **`DeadIsland2.AssetPatcher.exe`**. The first time, it asks for `retoc.exe` and the game's folder, then remembers both in `Config.ini`.

An already packed mod works too: drop its `.utoc`, `.ucas` or `.pak`, with the files next to each other.

### 5. Install It
Three files appear in the `Patched` folder next to the executable. Copy all three to `Dead Island 2\DeadIsland\Content\Paks\~mods` and create `~mods` if it isn't there:

```
pakchunk99-DodylectableModificationsGarrett_99_P.pak
pakchunk99-DodylectableModificationsGarrett_99_P.ucas
pakchunk99-DodylectableModificationsGarrett_99_P.utoc
```

### Options
| Flag         | Effect                                                        |
| ------------ | ------------------------------------------------------------- |
| `--no-pause` | Closes the window when it's done instead of waiting for Enter |

```
DeadIsland2.AssetPatcher.exe "F:\Unreal Projects\DeadIsland\Saved\Cooked\pakchunk99-DodylectableModificationsGarrett_99_P" --no-pause
```

The exit code is 0 when everything went through and 1 when it didn't. (duh)

## Meshes
### Skeletal Meshes
Rig your model to the game's skeleton with the same bone names and hierarchy, and make sure the dummy skeleton in your project is at the game's exact path.

A character is usually several meshes (first and third person, menu and some proxy meshes for physics), so replace all of them.

| Limit                         | Value                                                                                            |
| ----------------------------- | ------------------------------------------------------------------------------------------------ |
| Vertices Per Material Section | 65,535                                                                                           |
| Bones Per LOD                 | 256. Above that the sections keep separate bone maps, which can flicker (The log warns about it) |
| LODs                          | Inlined, not streamed. I only tested meshes with one LOD                                         |

The total can be higher than in any of the game's own meshes.

### Static Meshes
Simple and complex collision are supported, but navigation data is dropped because the game's own meshes have none.

Sockets, SpeedTree wind and occluder data are unsupported.

## Materials and Textures
You can't ship a new master material for the reasons stated above, so make a **material instance** whose parent is one of the game's own and give it your textures.

### 1. Make a Dummy of the Parent Material
1. Create a material (or instance) at the parent's **exact path**. Example: `/Game/DIShared/Core/Materials/M_Clothing`.
2. Add parameters with the **same names and types** as the original, including any typos or weird formatting. An asset viewer that reads the game shows them.
3. **Connect every parameter to an output**, through a chain of `Add` nodes if needed. It doesn't matter how it looks, but the editor hides parameters that aren't connected to anything and then you can't set them in an instance.

A game *instance* often makes a better parent than a master material because it already has the right switches turned on, so pick one that's used on something similar to what you need.

### 2. Make the Instance
Create a material instance as a child of the dummy, then change the texture slots. Scalars and vectors should work too, but I haven't tested them.

Static switches and Material Property Overrides aren't gonna work, so don't bother. Look for another parent that already has what you need.

### 3. Delete the Dummies Before Patching
Remove the dummy materials and any dummy textures from the cooked folder. They sit at the game's own paths, so shipping one would replace the real asset **everywhere in the game**.

The patcher refuses materials and warns about material instances that replace one of the game's. It can't tell a dummy texture from one you replaced on purpose, so check those yourself.

### Common Texture Parameters
| Parent       | Parameters to Use                                                                                                                                                                      |
| ------------ | -------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `M_Clothing` | `Diffuse Colour Map`, `Normal Map`, `Packed MRO Map (see tooltip!)`, `Packed ATA Map (see tooltip!)`                                                                                   |
| `M_Skin`     | Same as above. Heads also have wrinkle maps such as `Wrinkle Diffuse Colour Map` and `Wrinkle Normal Map`, so set these too or the original character's wrinkles can show on your face |
| `M_Hair`     | `Diffuse Colour Map`, `Packed Hair Data Map`                                                                                                                                           |

These masters are in `/Game/DIShared/Core/Materials/`. The names have to match exactly, including the `(see tooltip!)` part and the British "Colour".

### Hair Data Maps (`_AAAA`)
The `Packed Hair Data Map` holds four grayscale maps in one texture:

| Channel | Contents             |
| ------- | -------------------- |
| Red     | Root to Tip Gradient |
| Green   | Depth                |
| Blue    | Strand ID            |
| Alpha   | Alpha, duh           |

*I eyeballed them so I could be wrong, take this with a grain of salt.*

## Reading the Log
Every run prints a report and saves it as `Patcher.log` next to the executable.

```
- Asset: /Game/DI2/Art/Characters/Players/MaleRogue/SK_MaleRogue
  - Replaces the game's package in pakchunk1-WindowsNoEditor
  - Type: SkeletalMesh
  - Result: Converted
```

| Line                                           | Meaning                                                                    |
| ---------------------------------------------- | -------------------------------------------------------------------------- |
| `Replaces the game's package in (Path)`        | The path matches one of the game's assets                                  |
| `New package (The game has none at this path)` | Right for your own additions. For a replacement, the path is wrong         |
| `Result: Converted` / `Unchanged`              | Changed to the game's layout / Already fine as-is                          |
| `Result: Refused`                              | Can't be shipped. The reason is on the next line, and nothing gets written |
| `Missing: ...` under **Imports**               | Your mod refers to something that's in neither the game nor the mod        |

## Troubleshooting
| Problem                                         | What to Check                                                                                                                             |
| ----------------------------------------------- | ----------------------------------------------------------------------------------------------------------------------------------------- |
| "This type of asset can't be converted"         | A dummy or an unneeded asset is still in the cooked folder. Delete it                                                                     |
| "The instance has its own shaders"              | A static switch or property override is changed. Reset it, see [above](#2-make-the-instance)                                              |
| "The mesh is already in Dead Island 2's layout" | You dropped a mod that's already patched                                                                                                  |
| "No .uasset files under (Path)"                 | Drop the folder that contains `DeadIsland\Content`, with cooked files in it                                                               |
| The parameters don't show up in my instance     | The dummy's parameters aren't connected to an output                                                                                      |
| Nothing changes in the game                     | Look for `New package` in the log where you expected `Replaces`. Check that all three files are in `~mods` and that the name ends in `_P` |
| The mesh has no material or the wrong one       | Look for `Missing` in the log and check the material's path                                                                               |
| The mesh is broken or doesn't move              | Look for a missing skeleton in the log, then compare the bone names and hierarchy with the original                                       |
| It asks for the wrong game or retoc folder      | Delete `Config.ini` next to the executable and run it again                                                                               |

Still stuck? Open an issue with your `Patcher.log`. It contains folder paths from your PC, so remove anything private first. Don't upload game files.

## Format Notes
For the curious and for anyone writing their own tools. This is the short version, the details are in the [docs](docs) folder.

| Format           | What's Different                                                                                                                | Details                                      |
| ---------------- | ------------------------------------------------------------------------------------------------------------------------------- | -------------------------------------------- |
| SkeletalMesh     | Indices are per section, each section has a table of body parts for the gore system, and each LOD can have a deformation stream | [SkeletalMesh](docs/SkeletalMesh.md)         |
| StaticMesh       | Two extra values per LOD, one distance field per mesh and one bool less                                                         | [StaticMesh](docs/StaticMesh.md)             |
| MaterialInstance | A 20-byte hash instead of the compiled shaders. Instances without their own shaders are stock                                   | [MaterialInstance](docs/MaterialInstance.md) |
| Texture2D        | Stock, except for a handful of vertex animation textures                                                                        | [Texture2D](docs/Texture2D.md)               |
| Containers       | Same as Epic's, except for maps with structs in them                                                                            | [Container](docs/Container.md)               |

## Building
You need Windows, Visual Studio 2022 or newer with the C++ workload (the released executable is built with 2026) and CMake 3.25+, which comes with it.

In Visual Studio, open the folder and pick the **Release** preset, or from a *Developer Command Prompt (x64)*:

```
cmake --preset release
cmake --build --preset release
```

The finished executable is copied to `dist\`.

| Preset    | Builds                                                  |
| --------- | ------------------------------------------------------- |
| `release` | The optimized executable, copied to `dist\`             |
| `debug`   | The executable with debug information, in `build\debug` |

<details>
<summary><b>Where Things Are</b></summary>

| Path and Item                           | Contents                                                |
| --------------------------------------- | ------------------------------------------------------- |
| `source/Patcher.cpp`                    | The program: Input, Report 'n' Output                   |
| `source/ClassPolicy.*`                  | What may ship and what happens to it                    |
| `source/Packaging.*`, `source/Config.*` | Running retoc, temporary folders, `Config.ini`          |
| `source/Unreal/`                        | Epic's formats: Packages, Containers, Meshes, Collision |
| `source/Dambuster/`                     | The developers' changes and the converters              |
| `docs/`                                 | How the formats differ from stock                       |

</details>

## Credits
- Dambuster Studios for the awesome game.
- [trumank](https://github.com/trumank) for [retoc](https://github.com/trumank/retoc) which does all the container work.
- [NoobInCoding](https://github.com/rm-NoobInCoding) for [UniversalSigBypasser](https://github.com/rm-NoobInCoding/UniversalSigBypasser) so the mods work in-game.
- [CUE4Parse](https://github.com/FabianFG/CUE4Parse) as a reference and starting point for the game's asset formats.
- [FrankByDaylight](https://x.com/FrankByDaylight) for being the benefactor behind this project. *(fancy word for paying for it lol)*
- Google for CityHash which is used in the engine.

### CityHash 1.1
Used in `source/Unreal/CityHash.cpp/h`:
```
Copyright (c) 2011 Google, Inc.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```
