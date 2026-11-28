# Initial 512 review

All five authorized 512 experiments completed successfully, strictly serially in 03, 04, 05, 01, 02 order. Total recorded subprocess wall time: about 12 minutes 43 seconds. Peak process RSS: 9.26–13.10 GiB. Config provenance and GLB hashes verified for all five outputs. No 768 inference was launched; no head winner is selected.

The software witness renders are wireframe-like projected mesh evidence, not full PBR viewer screenshots. Their fixed z-up labels do not match these GLBs: the rightmost `top_xy` panel shows an upright view; the middle panel shows a sideways profile. This orientation mismatch is in the witness view convention, not proof of bad GLB orientation.

Visual observations from reports/contact-sheet.png:

- 01 preserves the stylized character silhouette and spread-arm pose. Detached geometry is visible below the main body in other projections; inspect the GLB before any cleanup choice.
- 02 preserves the realistic body's narrower pose, clothing and back accessory; hair/back geometry appears irregular in these projections. Input framing already truncates the legs.
- 03 / seed 42: recognizable frontal head, neck and dark hair; frontal facial regions appear more even than the other head witnesses, though eye appearance is poorly represented by this renderer.
- 04 / seed 123: recognizable head; hair/face rendering shows denser fragmented shading and pale hair patches in the witness.
- 05 / seed 456: recognizable head with larger visible facial facets and irregular hair volume in the witness.

These are provisional observations only. All runs contain substantial cleanup/splitting in their logs. Surface repair reported `dominant sheet ambiguous` for 01, 02, 04 and 05; 03 reported `dominant sheet selected`. Exit success and face counts do not establish manifoldness or MetaHuman suitability. Review the actual textured GLBs before selecting 03, 04 or 05 for row 06. Body outputs are ineligible.

Artifacts live in runs/<id>/model.glb, with checkpoints, run.json, timestamped generation logs, witness.png and witness.json. The sibling trellis2mlx working tree remains unchanged. No commits were made.
