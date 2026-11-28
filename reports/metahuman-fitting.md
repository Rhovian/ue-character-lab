# Head cleanup and MetaHuman fitting assessment

The original run06 GLB remains unchanged: SHA256 `867c511548821765459e41bf3e79696e0186e7a011f4986777975e210a390987`. No new inference or UE editor action occurred during this phase.

## Cleanup result

A separate, neutral-colored fitting proxy is in `runs/fitting-proxy/model.glb`. The source albedo/UVs are not preserved on that proxy. [Comparison](fitting-proxy-comparison.png) shows the original and proxy in matching clay views. Hair artifacts, imperfect eyes and raised brows are not anatomical repairs; there is visible voxel texture on the proxy surface. This is geometry for a controlled fitting test, not a finished render asset.

The successful recipe uses trimesh 5.2.2's unsigned subdivide surface occupancy at 384 voxels along the source's longest dimension, one-voxel morphological closing, hole filling, native marching cubes, the largest face-connected component and 10 Taubin iterations. The proxy is dense because a subsequent 500K simplification failed topology checks. It has 1,255,016 vertices and 2,529,636 triangles, consistent winding, and a single connected component. Blender independently reports zero boundary edges, zero non-manifold edges and zero degenerate faces under the audit's 1e-12 area threshold, after a temporary 1e-6 weld.

The OBJ roundtrip is watertight and single-component, retains all 2,529,636 triangles and is 146,768,046 bytes. Its Y height is about 30.08 cm after scaling against an assumed 30cm source-head height. This scale is provisional, not a measurement of the depicted person. Source/export axes are Y-up and +Z-front; check orientation/scale in the editor before fitting.

### Facial preservation gate and limits

The gate uses a source-hash-specific polygon over exposed central facial skin in the 640px frontal review view. It excludes hair and ears, and filters samples by front-ray visibility. It compares sampled nearest-surface distance in both directions; it is not an anatomical correspondence measurement or a full Hausdorff bound.

| Direction | Front-visible vertex samples | P95 source units | P99 source units | Max source units |
|---|---:|---:|---:|---:|
| Source to proxy | 11055 | 0.002912 | 0.003583 | 0.010537 |
| Proxy to source | 8940 | 0.002375 | 0.002682 | 0.004344 |

The source's longest dimension is about 0.995 units. Source-to-proxy P99 is therefore about 0.36% of head height, or about 1.08mm at the assumed 30cm scale. The maximum is about 3.18mm at that assumed scale. The gate requires P95 <= 2 voxel pitches and P99 <= 4 pitches. Both directions pass.

An earlier broader rectangular region failed P99: its outliers projected around hairline/ear regions. That evidence is retained in `runs/fitting-proxy/wide-roi-diagnostic.json`, including pixel locations. Those regions can move much farther (up to about 2.9% of head height), so the narrower facial result is explicitly not whole-head likeness acceptance. The mask is documented in `scripts/check_proxy.py` and saved in validation.json. Visual front/profile review supports preservation of the central facial shape, while voxel bands and residual hair remain visible.

### Rejected trials

- Signed Blender voxel remesh alone erased most of the face. Rejected visually.
- Non-manifold Solidify followed by voxel remesh created long spikes. Rejected visually.
- Quadric simplification to 500K faces broke watertightness and split components. Rejected by geometry gate; retained the dense proxy instead.
- Broad unfiltered/rectangular correspondence checks exceeded their P99 band; localized and retained the failures rather than treating them as likeness acceptance.
- The initial polygon check hit Blender 5.3's index-returning tessellation API rather than the vector return expected by the draft code; corrected before the passing gate. Initial Ruff findings were unused imports/noqa and import ordering, all fixed.

Rejected geometry is under explicitly named `runs/fitting-proxy-rejected-*` directories. Do not use those candidates for fitting.

## Current fitting route

Use UE 5.8 MetaHuman Creator's **Import > From Custom Mesh**, in Head And Body mode with only the head slot populated. It accepts arbitrary topology and offers Auto Solve plus manual curve/keypoint refinement. It does not repair severe scan defects. [Epic: From Custom Mesh](https://dev.epicgames.com/documentation/metahuman/metahuman-creator-from-custom-mesh-tool-in-unreal-engine?application_version=5.8).

The older Identity route remains an alternative, with eye/sclera visibility requirements; it is not the required first route for this 5.8 test. [Epic: From Mesh](https://dev.epicgames.com/documentation/metahuman/from-mesh?application_version=5.8).

The local `/Users/Shared/Epic Games/UE_5.8` installation contains Mac MetaHumanCharacter and MetaHuman Animator binaries. The Animator plugin declares Mac support. Epic's current hardware page includes Apple hardware and recommends M2 Ultra; the M2 Max here is below that recommended GPU class. Core Data availability and runtime plugin loading still need checking in the editor. [Epic hardware requirements](https://dev.epicgames.com/documentation/metahuman/metahuman-hardware-requirements-in-unreal-engine?application_version=5.8).

The installed `MetaHumanCharacterEditorSubsystem.h` also declares Python/Blueprint-callable `GetMeshDataForConforming`, `TrackFaceLandmarksFromImage` and `ConformToTargetMeshes`. The latter requires a character open for editing. These declarations are evidence of an automation path, not proof that a live fitting call succeeds. The basic MetaHumanGenerator MCP toolset does not itself establish arbitrary-mesh conform support.

## Concrete UE handoff

The repo rule in [AGENTS.md](../AGENTS.md) says: “UE editor/MCP work belongs to the later phase; coordinate editor ownership with the lead.” No editor was opened/contacted, no plugin/project setting was changed, and no Unreal asset was created in this worker phase.

Lead-owned fitting test:

1. Use an isolated character project in this repository; keep these experiments out of ue-forest. Check MetaHumanCharacter/Core Data and establish asset/LFS policy before saving UE binaries.
2. Import `runs/fitting-proxy/head-proxy-cm.obj` as the neutral proxy and `runs/fitting-proxy/reference/source-06-cm.obj` with its colocated MTL/PNG as the textured reference. Check the orientation and provisional scale against Blender.
3. Create a MetaHuman Character and perform a head-only custom-mesh fit. Compare the textured source and proxy as alternative inputs; do not supply either experimental body.
4. Review/edit eye and lip curves if automatic tracing is poor. Keep refinement conservative around voxel noise and hair; inspect front and both profiles against the original. Record actual solve success/failure and fixed comparison captures.

Do not call the head MetaHuman-ready until that test succeeds. No rigging, backend submission, DNA export or UE transfer has been claimed.
