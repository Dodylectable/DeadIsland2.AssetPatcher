# Containers and Packages
The game's assets are in Epic's IoStore format (`.utoc` and `.ucas`). The packages inside match Epic's 4.25Plus branch and the container itself is the newer version from 4.27, so existing tools like retoc work with it.

| Layer               | Version                                                                             |
| ------------------- | ----------------------------------------------------------------------------------- |
| Container (`.utoc`) | Version 3 like 4.27, so use `--version UE4_27` with retoc. 4.25Plus is on version 2 |
| Packages            | Same as 4.25Plus and 4.27                                                           |

## Packages
A package in a container isn't a `.uasset` with a different wrapper. The header is completely different, Imports are hashes instead of paths and the exports are stored in the order they load.

Two things that are easy to get wrong:
- The exports are in the order of the `Serialize` commands in the export bundles so add up `CookedSerialSize` to find one. `CookedSerialOffset` is the offset in the original cooked file.
- Chunk offsets in the `.utoc` count uncompressed data. The compressed block table has the real ones.

## Properties
Properties are tagged by name so no mappings (`.usmap`) are needed. It also means that a property which only exists in the game or only in stock doesn't break anything, it just keeps its default.

### Maps With Structs
The one thing Dambuster changed. When the key or value of a map is a struct, the game writes a full property tag for it before the map's contents, with the key's first:

| Field             | Size | Value                               |
| ----------------- | ---- | ----------------------------------- |
| Name              | 8    | The map property's name             |
| Type              | 8    | `StructProperty`                    |
| Size              | 4    | The bytes left after all these tags |
| Array index       | 4    | 0                                   |
| Struct name       | 8    | For example `AnimSetEntry`          |
| Struct GUID       | 16   | 0                                   |
| Has Property GUID | 1    | 0                                   |

`NumKeysToRemove`, `Num` and the elements come after that, as in stock. Other maps are stock. The assets the patcher converts don't have any maps.

## The Empty `.pak`
The engine only loads a container if there's a `.pak` with the same name next to it. retoc writes one as pak version 11 but UE4.25 stops at anything newer than version 9.

So the patcher writes its own: Version 3 with no files in it.

## Missing Imports
Stock 4.25Plus skips an import it can't find and carries on. The patcher checks every import against the game and the mod and warns about the missing ones because the asset would load with that reference empty. A mesh without its skeleton is the usual one from a wrong path like my mistake with `/Game/DICore/` instead of `/Game/DSCore/`. (#skillissue)
