# Blender inspection

Inspected all five existing GLBs in Blender 5.3.0 (02f0899d78e3), using Cycles CPU, 16 samples, 640×640, orthographic cameras and a shared neutral studio. No regeneration, geometry repairs, smoothing or edits to original GLBs. Each model has six textured directions and two material-override clay views. Raw facets are retained. Fixed camera-direction labels are not semantic front/side labels for run 02, whose inferred facing differs from the other models; its opposite-side view shows the face.

Review sheets: [heads](blender-heads.png), [bodies](blender-bodies.png). Each row starts with its original reference. Individual renders, geometry audits and review.blend files are under ignored runs/blender/<id>/. The seed-42 head Blender file and both sheets were opened in the desktop applications.

| Run | Observation | Assessment |
|---|---|---|
| 03 / 42 | Recognizable face and profile, but faceted cheeks/jaw, dark eyes, rough layered hair and invented rear hair shape. | Tentative choice for the controlled 768 experiment; not accepted for transfer. |
| 04 / 123 | Softer-looking clay facial surface than 03, but redder face texture, pale streaked hair, altered eyelids/lips and invented bun. | Plausible alternative, particularly if judging shape separately from texture. |
| 05 / 456 | Strong cheek/jaw facets, patchy facial/eye surface, exaggerated hair volume. | Weakest head of the three in these views. |
| 01 / 42 | Broad silhouette, clothing and spread-arm pose survive; face/hands lose detail. Detached fragment is conspicuous behind the body. | Useful style experiment; not a finished character. |
| 02 / 42 | Clothing, cybernetic arm and accessory remain recognizable; face is obscured, hair is ragged, silhouette/facing drift and legs remain truncated. | Useful comparison with 01, but input pose/framing also differ, so style is not isolated. |

Recommendation: keep 03 / seed 42 as the tentative next 768 experiment, consistent with the operator's preference. Confidence is limited: 04 has a smoother-looking facial surface and could be preferable for shape work. None preserves the source's eye appearance well, and none is accepted as a ready MetaHuman input. Higher resolution must be evaluated; it is not a guaranteed repair.

The numerical audit operates on a temporary BMesh with vertices welded at 1e-6 Blender units to reduce UV-seam false positives; original imported mesh data and GLBs remain unchanged. Non-manifold counts below include boundary edges. Hair, open scan surfaces, overlapping sheets and coincident geometry contribute; this whole-mesh audit does not isolate facial skin or prove whether a later identity solve will work.

| Run | Welded vertices | Faces after temporary weld | Boundary edges | Non-manifold edges incl. boundary | Degenerate faces |
|---|---:|---:|---:|---:|---:|
| 03 | 65077 | 183687 | 26377 | 80973 | 0 |
| 04 | 69645 | 183005 | 17045 | 65503 | 0 |
| 05 | 68181 | 189589 | 29797 | 90107 | 0 |
| 01 | 64182 | 183167 | 22818 | 83180 | 0 |
| 02 | 47202 | 154688 | 24891 | 85493 | 0 |

Reproduce the render/audit with:

```sh
/Applications/Blender.app/Contents/MacOS/Blender --background --python scripts/blender_review.py -- --ids 03 04 05 01 02
```

The final full invocation exited 0 and saved 40 rendered PNGs plus five review.blend files and five geometry.json audits. Initial one-view smoke render also exited 0; no render/check failures. Blender printed use_nodes deprecation notices for a future Blender 6 release; rendering succeeded on installed 5.3. Five existing unit tests pass, Ruff passes, prep reused all cached hashes, and dry-run still prints the original commands with row 06 pending. No 768 selection or inference was performed.
