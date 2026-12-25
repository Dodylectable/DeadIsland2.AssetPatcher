# StaticMesh
Stock UE 4.25 with four small changes.

Everything not listed here is stock. The names of Dambuster's fields are from my own findings, and **+** marks the fields they added.

## What Changed
| Change                                                         | Where                                                                    |
| -------------------------------------------------------------- | ------------------------------------------------------------------------ |
| **+** `unk_lod` (`uint32`)                                     | Each LOD, after `MaxDeviation`                                           |
| **+** `unk_tail` (`int32`)                                     | The end of each LOD's buffers, after the area-weighted samplers          |
| One distance field for the whole mesh instead of one per LOD   | After the LODs                                                           |
| One bool instead of `bHasOccluderData` and `bHasSpeedTreeWind` | After the screen sizes. It's always 0 and I don't know which one is gone |

A streamed LOD has its buffers in the `.ubulk` so that's where its `unk_tail` is too.

### `unk_lod`
0 on most meshes. Meshes with proxy LODs have `0, 0, 2, 2, etc.` and a few have `0, 1, 2, 3, etc.`

It could be the LOD whose UV or lightmap layout is used since a proxy LOD has its own UVs. That's only a guess. 0 is right for a mesh without proxy LODs.

### `unk_tail`
-1 on nearly every LOD otherwise a small multiple of 4. No idea what it is but it isn't tied to the number of sections or lightmap UV charts.

## LODs
A mesh has one flat list of LODs: The ones that were cooked out first, then the streamed ones and then the inlined ones. A mesh with `MinLOD = 1` still lists LOD 0 with its sections just without any buffers.

A streamed LOD is followed by 88 bytes that look unfamiliar but are stock. They come from `FStaticMeshLODResources::SerializeAvailabilityInfo`.

## Collision
A static mesh package usually has two more exports and both are stock:

| Export         | In the game                                                                                         |
| -------------- | --------------------------------------------------------------------------------------------------- |
| `BodySetup`    | Cooked as `PhysXPC` and inlined with PhysX convex meshes version 13 and triangle meshes version 15  |
| `NavCollision` | No cooked navigation data                                                                           |

## Converting a Stock Mesh
1. Add `unk_lod = 0` to each LOD.
2. Add `unk_tail = -1` to the end of each LOD's buffers, including the ones in the `.ubulk`.
3. Keep the distance field of LOD 0 and drop the others.
4. Drop one of the two bools at the end. Both have to be 0, so a mesh with occluder or SpeedTree data can't be converted.
5. Fix the bulk data headers of the streamed LODs: `ElementCount` and `SizeOnDisk` grow by 4, and `OffsetInFile` grows by 4 for every streamed LOD before it. `FStaticMeshBuffersSize` stays the same.
6. Check that the `BodySetup` uses the PhysX versions above.
7. Drop the cooked formats of the `NavCollision`. A stock cook writes one by default.

Streamed LODs need the bulk data flags `0x10501` which is `PayloadAtEndOfFile`, `PayloadInSeperateFile`, `Force_NOT_InlinePayload` and `NoOffsetFixUp`. The last one is a must because the IoStore loader can't fix the offsets by itself. The cooker sets it as long as legacy bulk data offsets are off.

> [!NOTE]
> The patcher does all of this but a converted static mesh hasn't been tried in the game yet.
