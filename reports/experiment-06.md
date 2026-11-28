# Experiment 06: 768 head versus 512 baseline

Selected run 03 / seed 42 after Blender review and operator authorization. Reused exactly the same prepared head PNG (SHA256 6561d6ed632a7a351ab11efca6eb3c365254d95f9e1e7aedf95bb33ac7d63f57), sibling SHA 449bfbc011401fe03d684a01f0b1068bfe8f6ceb, 12 steps and finishing flags.

| Measurement | Run 03 baseline | Run 06 |
|---|---:|---:|
| Generation | single-pass 512 | cascade 768 (not reduced) |
| Face target | 200000 | 500000 |
| Texture map size | 1024 | 4096 |
| Wall seconds | 172.3 | 429.1 |
| Peak RSS GiB | 11.80 | 17.13 |
| Final faces | 183689 | 462351 |
| GLB bytes | 14851048 | 52624340 |
| Exit code | 0 | 0 |

Output: runs/06/model.glb; SHA256 867c511548821765459e41bf3e79696e0186e7a011f4986777975e210a390987. Full log, checkpoints, timing and provenance are retained in runs/06/. No sibling modifications or commits.

The matrix changes cascade resolution, face target and texture size together; this comparison evaluates that complete recipe, not resolution in isolation. The 768 cascade used 8,424 high-resolution tokens, decoded about 3.03 million voxels, extracted 5.83 million raw faces, then cleaned down to 462,351. Exterior repair again reported an ambiguous dominant sheet.

## Blender findings

[Compact comparison](head-resolution-comparison.png) and [all eight views](blender-512-vs-768.png) show baseline on the top row, 768 on the bottom. Both use the same Blender Cycles CPU studio/camera recipe and unedited imported GLBs. No smoothing or repair was applied for the screenshots. Each row is independently framed to its bounds; positions are not a registered shape-difference measurement.

- The 768 forehead, cheeks, nose, lips, jaw and neck are visibly smoother, with much less of the large triangular faceting seen at 512. Both three-quarter views and the clay views support this observation.
- The eyes remain unsuitable as finished eyes: pale/gray centers, dark irregular borders and no faithful source irises. Eyebrows look thick and raised from the forehead.
- Hair remains rough and layered, with tears/gaps, spikes, broad pale gray areas and an invented rear hairstyle. A dark defect near the front hairline remains visible.
- Face proportions/profile still deviate from the input; smoother is not equivalent to identity accuracy. The neck has ridges and an open cut base.

Recommendation: retain 06 as the better working head from this experiment and stop the seed sweep. Before trying a MetaHuman transfer, assess a separate face-only derivative and the actual target workflow. No claim of successful identity fitting, rigging or UE import is made; none has been attempted. Eye/hair cleanup and face-surface validation remain open. Preserve the original GLB and checkpoints for finishing experiments.

The temporary welded BMesh audit reports 219396 vertices, 462351 faces, 65309 boundary edges and 135178 non-manifold edges including boundaries; zero faces below the 1e-12 area threshold. This whole-mesh diagnostic includes hair/open-sheet geometry and cannot establish the face region's fitness by itself. Absolute edge counts also grow with mesh density, so these numbers are not a normalized quality score.

Blender review artifacts: runs/blender/06/{review.blend,geometry.json,front.png,three-quarter.png,side.png,back.png,opposite-side.png,opposite-quarter.png,clay-front.png,clay-side.png}. The compact comparison was opened in Preview and the 768 inspection file in Blender.
