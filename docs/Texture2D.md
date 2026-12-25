# Texture2D
Stock UE 4.25 so a cooked texture works as it is. The only exception is a handful of vertex animation textures.

## Vertex Animation Textures
Bit 28 (`0x10000000`) of `PackedData` means that 8 more bytes follow the pixel format name:

| Field           | Type    | Notes                               |
| --------------- | ------- | ----------------------------------- |
| **+** `unk_min` | `float` | Probably the lowest position value  |
| **+** `unk_max` | `float` | Probably the highest position value |

I only found four textures that use it:
- `PT_VertAnim_MutatorEsc_Transform_P`
- `PT_VertAnim_MutatorReveal_Transform_P`
- `PT_VertAnim_Mutator_Transform_P`
- `PT_VertexAnim_Crow_02`

They're `PF_A2B10G10R10` with a compression setting stock doesn't have; `TC_VertexAnimPos`. The two floats are most likely the range that the 10-bit channels cover.

A tool that doesn't know about bit 28 reads a huge slice count instead.

## Hair Data Maps (`_AAAA`)
This isn't a format change but rather how `M_Hair` packs four grayscale maps into its `Packed Hair Data Map`:

| Channel | Contents                                                     |
| ------- | ------------------------------------------------------------ |
| Red     | Root to tip gradient, Dark at the root and bright at the tip |
| Green   | Depth                                                        |
| Blue    | Strand ID, One random value per strand                       |
| Alpha   | Alpha                                                        |

The master also has separate `Root`, `Depth`, `Unique_Hair_Value` and `Alpha` parameters. They're used when the `Use Packed Hair Data Map` switch is off, which it almost never is.

The channels come from looking at the textures and not from the shader so take them with a grain of salt. Green is the one I'm least sure about.

### Import Settings
The game isn't consistent here:

| Setting     | Value                                                 |
| ----------- | ----------------------------------------------------- |
| Compression | Mostly `TC_BC7`, Sometimes `TC_Masks` or `TC_Default` |
| sRGB        | On for most characters, Off for the default textures  |
| LOD Group   | Mostly `TEXTUREGROUP_Character`                       |

sRGB changes how bright the maps come out so use the same settings as the texture you're replacing.
