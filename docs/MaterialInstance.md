# MaterialInstanceConstant
Tagged properties, and a hash if the instance has its own shaders. An instance without its own shaders is stock, which is why those work in mods.

## Layout
| Part                             | Without its own shaders | With its own shaders                       |
| -------------------------------- | ----------------------- | ------------------------------------------ |
| Tagged properties                | Yes                     | Yes, `bHasStaticPermutationResource` is on |
| `bHasGuid` (`uint32`)            | 0                       | 0                                          |
| **+** `shaderMapHash` (20 bytes) | No                      | Yes                                        |

Stock writes the whole compiled shader map where the hash is.

An instance gets its own shaders when it changes a static switch or a Material Property Override such as the blend mode, shading model or two-sided.

## The Hash
- Two instances with the same parent, static parameters and property overrides always have the same hash. Textures, scalars and vectors don't affect it.
- It most likely points to a shader map stored somewhere else. I don't know where, or how the hash is computed.

So there's no way to write one for a new combination, and the shaders for it wouldn't exist in the game anyway.

In theory you could copy the hash from one of the game's instances together with its static parameters and property overrides. I haven't tried it and the patcher doesn't do it.

## Referenced Textures
`CachedReferencedTextures` lists the textures of the **master material** and not the instance's own. A cook fills it from the dummy parent in your project, so give the dummy the game's default textures at the game's paths, or leave them empty.

An instance without its own shaders renders with its parent's so this list doesn't affect how it looks. The textures in it still get loaded so they have to exist in the game or the mod.

## Master Materials
Their compiled shaders are inside the package and depend on the developers' version of the renderer so a new one can't be made with the stock engine.

They're still useful to read because `CachedExpressionData` has the name and default value of every parameter. The game stores it differently from stock:

| Part         | Stock                                                          | Game                                                               |
| ------------ | -------------------------------------------------------------- | ------------------------------------------------------------------ |
| `Parameters` | `Entries[5]`, one entry per parameter type with its own arrays | One set of arrays for all types, plus `Offsets[5]` and `Counts[5]` |

The parameters of a type start at `Offsets[Type]` and there are `Counts[Type]` of them. The types are in the stock order: Scalar, Vector, Texture, Font, Runtime Virtual Texture. A missing offset or count is 0.

Static Switches aren't in there; Only the instances that change them have their names.

## Properties Only the Game Has
These are tagged by name so a stock instance just doesn't have them:

| Name                                                       | Where                                 |
| ---------------------------------------------------------- | ------------------------------------- |
| `bDisableVariableRateShading`                              | Materials, instance overrides         |
| `bOverride_DisableVariableRateShading`                     | Instance overrides                    |
| `MSM_SubsurfaceDerived`                                    | A shading model in instance overrides |
| `bUsedWithSplatter`, `EnableREZ`, `bUseQualityLevelsAsLOD` | Materials                             |

Stock materials have `bScreenSpaceReflections` too but in the game an instance can override it.
