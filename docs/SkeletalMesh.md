# SkeletalMesh
Stock UE 4.25 with two additions: A table of body parts at the end of each section and a deformation stream plus a flag at the end of each LOD. Indices are also stored per section.

Everything not listed here is stock. The names of Dambuster's fields are from my own findings and + marks the fields they added.

## Things to Know
| Property                                      | In the game's meshes                                                  |
| --------------------------------------------- | --------------------------------------------------------------------- |
| LODs                                          | Always inlined, Never streamed to a `.ubulk`                          |
| Indices                                       | Always 16-bit                                                         |
| Bone indices                                  | Always 8-bit with 4 or 8 influences, `bVariableBonesPerVertex` is off |
| Tangents                                      | 8-bit                                                                 |
| UVs                                           | Almost always half precision; 1 to 4 channels                         |
| Cloth, skin weight profiles, ray tracing data | None                                                                  |

## Indices
Index and adjacency values are relative to the section's `BaseVertexIndex`, In stock they're relative to the whole LOD.

The only limit is 16 bits. Some of the game's meshes have indices that point past the end of their own section into the next one so don't treat that as an error.

## Sections
The stock fields end with `DupVertData`, `DupVertIndexData` and `bDisabled`. The game keeps all three and adds two more:

| Field                             | Type               | Notes                                                                                          |
| --------------------------------- | ------------------ | ---------------------------------------------------------------------------------------------- |
| `DupVertData`, `DupVertIndexData` | Two `TArray`s      | Stock but always empty                                                                         |
| `bDisabled`                       | `bool32`           | Stock. The game uses it for [shared sections](#shared-sections)                                |
| **+** `SubRanges`                 | `TArray<SubRange>` | 18 bytes per entry                                                                             |
| **+** `BoneMapIndex`              | `uint16`           | Which of the LOD's distinct bone maps the section uses, counted in the order they first appear |

### SubRange
| Offset | Field             | Type     | Notes                                                                  |
| ------ | ----------------- | -------- | ---------------------------------------------------------------------- |
| `0x00` | `NumTriangles`    | `uint32` |                                                                        |
| `0x04` | `BaseIndex`       | `uint32` |                                                                        |
| `0x08` | `BaseVertexIndex` | `uint32` |                                                                        |
| `0x0C` | `NumVertices`     | `uint16` |                                                                        |
| `0x0E` | `bVisible`        | `bool32` | The name is a guess. It's 0 on the parts named `_Exposed` and `_Break` |

The sub-ranges of a section cover all of its triangles and vertices in order, without gaps or overlaps.

Each one looks like a body part that the gore system can show, hide or remove on its own. The character's `CharacterMaterialMasks` export has their names in the same order, like `LungMidL`, `SkullLeftFront` and `ThighL1_Break`.

### Shared Sections
A section with `bDisabled = 1` keeps its counts, material and sub-ranges but its vertices and indices are in another mesh. The `SharedRenderData` property says which one: it maps `{LOD, BaseSection}` to `{Mesh, SharedSection}`.

This is how the zombies all reuse the same organs and bones, from `SK_ZombieViscera`, `SK_Skeleton` and `SK_SkeletonBreak`.

### Bone Maps
A stock cook gives each section its own bone map with only the bones it uses. The game's characters share maps between sections, and often have a single one for the whole LOD.

This matters. A custom mesh with several sections flickered in the game until its maps were merged into one.

## Deformation Stream
It comes at the end of each LOD, after the skin weight profiles and ray tracing data, which are both empty:

| Field                 | Type       | Notes                                                         |
| --------------------- | ---------- | ------------------------------------------------------------- |
| **+** `Stride`        | `uint32`   | 8, or 0 when there's no data                                  |
| **+** `NumVertices`   | `uint32`   | The LOD's vertex count, or 0 when there's no data             |
| **+** `Data`          | Bulk array | One `half4` per vertex. Only there when `NumVertices` isn't 0 |
| **+** `bHasSubRanges` | `bool32`   | 1 when the LOD's sections have sub-ranges                     |

What the `half4` seems to hold:
- **XYZ** is an offset in mesh units. On skin it mostly points inward.
- **W** is 1 on the flesh layer under the skin and 0 everywhere else.

My guess is that it's the `def_merged` morph target baked into a vertex stream, so a shader can dent the body and open wounds without using morph targets.

It's optional. Characters like `SK_Jacob` and `SK_Andrea` don't have it.

## Kinds of Meshes
| Kind                 | Sub-ranges | Flag | Deformation stream | Example        |
| -------------------- | ---------- | ---- | ------------------ | -------------- |
| Weapons and props    | No         | 0    | No                 | `SK_Mace`      |
| Characters           | Yes        | 1    | No                 | `SK_Jacob`     |
| Characters with gore | Yes        | 1    | Yes                | `SK_Butcher01` |

## Converting a Stock Mesh
1. Empty `DupVertData` and `DupVertIndexData`.
2. Merge the LOD's bone maps into one, with the bones in the order they're first used, and update the bone indices of the vertices. It fits 256 bones at most.
3. Subtract `BaseVertexIndex` from the indices and adjacency and store them as 16-bit. A section can't have more than 65,535 vertices.
4. Write the sub-ranges: one per section that covers all of it with `bVisible = 1` or none if the mesh has a single section.
5. Write `BoneMapIndex`.
6. Write an empty deformation stream then the flag: 1 with sub-ranges and 0 without.

Stock adjacency can point at a neighbor's vertex in another section, which doesn't fit step 3. Use the triangle's own corner instead since it's at the same position. The game's own meshes mostly do the same.

### Why the Sub-Ranges
This is what a character with 18 sections looked like in the game:

| Bone Maps       | Sub-Ranges      | Result                                |
| --------------- | --------------- | ------------------------------------- |
| One per section | None            | Stretched and flickering              |
| Merged          | None            | No flickering but scrambled triangles |
| Merged          | One per section | Looks right                           |

I don't know why it breaks without them, some of the game's own props have several sections and no sub-ranges.

## Still Unknown
- Whether a custom mesh can use the gore system. `CharacterMaterialMasks` goes by sub-range so both would have to match.
- What happens if the duplicated vertex arrays aren't empty.
