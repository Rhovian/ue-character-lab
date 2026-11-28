# AME character experiments

Offline TRELLIS input/style and head-seed comparison on M2 Max / 96 GiB, followed by a head-only 768 experiment. The content-only CharacterLab.uproject prepares the UE5.8 fitting test; only the Niles lead drives its editor. No inference has been run during pipeline setup.

Use the sibling environment (Python 3.11):

```sh
PY=/Users/tp/code/trellis2mlx/.venv/bin/python
"$PY" pipeline.py prep
"$PY" pipeline.py run --dry-run
# After inspecting runs/prep/matte-sheet.png:
"$PY" pipeline.py run --ids 03 04 05 01 02
"$PY" pipeline.py report
# Review facial outputs; copy selection.example.toml to selection.toml and choose 03, 04 or 05.
"$PY" pipeline.py run --ids 06
"$PY" pipeline.py report
```

`experiments.toml` is the matrix and shared configuration. Default order is 03, 04, 05, 01, 02, 06; a default run stops at 06 if selection is absent. All runs use 12 steps. Rows 01–05 use `--no-cascade` (single-pass 512), 200K target faces and 1K textures. Row 06 inherits the selected facial input/seed and uses a 768 cascade, 500K faces and 4K textures. Targets are not strict final face ceilings. Cascade token limits may reduce effective resolution; inspect the full log. The finishing recipe matches the sibling README: simplify first, no hole fill, exterior surface repair.

Inputs are immutable copies of `~/Desktop/AME-concept/{body-stylized,body-stylized-realism,head}.png`; `inputs/manifest.json` records SHA256. `body-concept.png` is excluded. The two body styles are compared separately and cannot win the head selection. Original drawings have opaque backgrounds and bottom-right signatures: inspect both the full matte and enlarged signature corner before spending GPU time. A surviving signature may become a floater; the pipeline does not silently retouch it.

Prep uses CPU rembg/U2Net once per unique source and retains RGBA cutouts. **Alpha handling:** at sibling SHA `449bfbc011401fe03d684a01f0b1068bfe8f6ceb`, `generate.py:2186` bypasses all preprocessing with `--no-rembg`; native DINO (`trellmlx/models/dinov3.py:327`) converts directly to RGB. Therefore RGBA cannot be passed directly expecting an alpha crop. Prep must save the sibling's alpha-aware, cropped, black-premultiplied RGB result for inference, alongside the review cutout. Provenance and hashes bind those exact pixels to every seed. U2Net weights may download on first prep, separately from the Hugging Face inference weights.

`runs/` is ignored. Each run contains `model.glb`, checkpoints, `run.json` and timestamped attempt directories with full `generate.log` and macOS `time -l` output. Metadata includes exact argv, clean sibling SHA, original/prepared hashes, exit code, elapsed seconds, peak RSS bytes, actual faces and bytes. The pipeline refuses a dirty sibling checkout. A matching successful record plus matching GLB hash skips; failures retry on the next invocation and preserve attempt logs. The repository-wide advisory lock rejects concurrent pipeline processes; launch all generation through this runner. It cannot coordinate unrelated GPU jobs. A 768 generation can approach 64 GiB; keep it serial.

`report` only calls the sibling software GLB witness renderer; it never invokes inference. It writes `reports/results.md` and, when completed runs exist, `reports/contact-sheet.png` (input | front/side/top witness). Witnesses help compare geometry but are not final material/MetaHuman acceptance. Commit pipeline, source images, manifests and reviewed reports; keep all inference artifacts under ignored `runs/`. Retain runs locally for finishing from checkpoints without re-inference.

## Checks

No CI is configured. Run these focused checks before handing changes back:

```sh
/Users/tp/code/trellis2mlx/.venv/bin/python -m unittest discover -s tests -v
ruff check .
/Users/tp/code/trellis2mlx/.venv/bin/python pipeline.py prep
/Users/tp/code/trellis2mlx/.venv/bin/python pipeline.py run --dry-run
```

## Reused conventions and later UE work

`ruff.toml` uses ue-forest's 120-column convention; `.gitignore` carries its Python/macOS/Niles exclusions. Input PNGs total about 4.5 MiB and are ordinary Git binary blobs here; forest's broad LFS rules and staged hook would require LFS pointers above 1 MiB. We intentionally avoid importing that asset policy into this small experiment repository. No remote LFS or hooks are configured. `.uasset`/`.umap` now use LFS attributes. The lead configures local LFS storage before importing them; no git config has been set by setup.

ue-forest's lead-only editor ownership, `scripts/editor.sh` lifecycle, `scripts/editor-py` queue, `scripts/editor-mcp` diagnostics, fixed-view review captures, asset budgets and staged-content checks can carry into the UE phase. The applicable lifecycle, queue and MCP tools are now ported here; forest map loading and C++ builds are excluded. No sibling files or editor/MCP state are modified by this pipeline.

## Blender mesh review

For real textured and clay inspection of completed GLBs, run Blender's installed Python interface:

```sh
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/blender_review.py -- --ids 03 04 05 01 02
```

This writes eight views, a temporary-weld geometry audit and an inspectable `review.blend` per model under `runs/blender/<id>/`, preserving original GLBs. `--quick` renders just the first view for setup checks. The reviewed comparison sheets and findings are linked in [reports/blender-review.md](reports/blender-review.md). No inference or UE editor is involved.

## Fitting proxy

A separate topology-cleaned proxy of the selected 768 head can be prepared and checked with:

```sh
/Users/tp/code/trellis2mlx/.venv/bin/python scripts/prepare_head.py
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/check_proxy.py
```

These scripts are pinned to the reviewed run06 source hash and its explicit central-face mask. Preparation uses unsigned surface occupancy, one-voxel closing, hole filling, largest-component selection and a small Taubin smoothing pass. It preserves the source GLB. The proxy has neutral color, not the original UV/albedo. The validation combines Blender topology checks with sampled, front-visible central-face surface distances; hair/ears are outside the likeness gate. It also renders the candidate for visual review. Passing these checks does not prove MetaHuman fitting or identity accuracy.

Artifacts are under ignored `runs/fitting-proxy/`: proxy GLB, an OBJ at a provisional 30cm reference-head height, a textured source OBJ/MTL/PNG in `reference/`, and provenance/validation JSON. Coordinates remain source Y-up/+Z-front. The dense proxy is intentional: a 500K decimation failed topology checks. Rejected candidates have explicitly named directories under `runs/`. Read [the fitting assessment](reports/metahuman-fitting.md) before choosing an input. UE editor operations remain with the Niles lead.

## Unreal fitting setup

Read [docs/unreal-fitting.md](docs/unreal-fitting.md) for the lead-only command sequence, verified5.8 API evidence, and numbered GUI fallback checklist. Setup is offline-validated; the editor, imports, solve and captures have not been run.

Additional offline checks:

```sh
/Users/tp/code/trellis2mlx/.venv/bin/python scripts/check_unreal_setup.py
bash -n scripts/editor.sh
```

## AME Blender references (fresh modelling track)

Build the neutral reference scene with Blender **5.3** (CPU only; no inference or Unreal):

```sh
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/blender_reference.py
# Optional override: append -- --height-cm 176.784 --output runs/blender-reference
```

The operator confirmed **176.784 cm is anatomical scalp-to-sole height, without hair**.
`references/` holds immutable copies of `~/Desktop/AME-concept/blender-a-pose/`:
`front.png`, `side.png`, `rear.png`, `bald-head.png`, `head-front-1.png`, `head-front-2.png`,
`head-side.png`. The manifest records SHA256, source folder, manual facial landmarks and uncertainty.
Body-image hashes match the previous a-pose originals. No hair is used for head-detail registration.

Ignored `runs/blender-reference/` contains `AME-reference.blend`, packed/prepared PNGs,
front/side/rear ortho renders, `landmark-sheet.png`, `head-comparison-sheet.png` and `landmarks.json`.
Body-sheet orange lines mark estimated scalp tops; blue lines mark hair tops, eyes (where visible),
chin, shoulder, crotch, knee and sole heights. The head sheet has four rows (bald, front-1, front-2,
side); columns are body crop | fitted detail | 50/50 overlay. Blue crosses are body facial landmarks;
orange crosses are detail landmarks. The JSON reports projected horizontal/vertical and Euclidean
errors in cm. Eye midpoint and chin **height** agree by construction; chin horizontal, nose and ear
errors remain independent diagnostics. These are 2D comparisons, not recovered facial depth.

Image planes are native image empties at 55% opacity, locked and visible only from their own
orthographic axis/side; use Numpad 1 / 3 / Ctrl-Numpad 1. Units are metres, with a scalp-height marker.
The `Head details - toggle one variant` collection has four subcollections, initially hidden via
view-layer visibility. Enable one subcollection at a time in the Outliner (or its layer collection's
`hide_viewport` property from Python). Detail plates sit 2–8 mm toward their viewer to avoid coincident
surfaces. No mesh or rig is assumed. Hidden check cameras remain; temporary render meshes/labels
are removed before saving. Reference-image empties themselves do not appear in beauty renders.

Scale uses detected central soles and an estimated **scalp**, not the image frame or hair silhouette.
The bald plate's y=122 scalp, y=499 eye and y=862 chin give a scalp/chin-to-eye/chin ratio of 740/363.
Transfer that ratio to front/side body facial spans; rear scalp uses the front estimate adjusted for
shoulder-row offset because its bun obscures the skull. Estimated scalp rows are 47.876 / 37.799 /
47.876, with judgement-based uncertainty ±8 / ±12 / ±15 body pixels (roughly ±1.1 / ±1.6 / ±2.1 cm).
This includes annotation, perspective and transfer uncertainty; it is not a statistical interval.
Hair tops remain visible above the target, approximately 5.03 / 4.58 / 6.00 cm respectively.
Head details use uniform scale and eye translation to fit eye/chin heights, with no facial warping or
rotation. The three-quarter-looking side head disagrees with the body profile; inspect the error table.

The images remain perspective references: side arms hang down, front/rear are A-pose; body hair is
long while head-detail hair is shoulder-length, and rear body hair has a bun/ponytail. These differences
are preserved. Rear chin is an inferred head/neck boundary (±20 px), side crotch is inferred (±25 px).
Small spreads do not establish anatomical accuracy. Corner alpha masks remove caption/watermarks
without cropping feet. Horizontal body-image centres share the origin. The side is mirrored to face
**screen-right (+image X)** in Blender's standard right view (+world X camera, YZ plane); that direction
is world +Y. Front/back use XZ planes.

Focused CPU-only check:

```sh
/Users/tp/code/trellis2mlx/.venv/bin/python -m unittest tests.test_blender_reference -v
```

## AME body blockout

With the Blender reference scene built, run the cage builder and the CPU fit comparison in order.

```sh
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/blender_body.py
/Users/tp/code/trellis2mlx/.venv/bin/python scripts/body_fit.py
```

Open `runs/body-blockout/AME-body.blend` for the connected, mirrored-and-applied quad mesh.
Its appended reference scene uses the original unmirrored body-side profile so AME faces −Y.
`fit-sheet.png` in the same directory shows all three overlays and the scored masks. `fit.json` records IoU and
signed model-minus-reference widths on visible pixels in 2 cm bands. Side scores exclude both sets of arms.

## AME quad head

With `runs/body-blockout/AME-body.blend` available, run the head build and the head-fit report in order.

```sh
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/blender_head.py
/Users/tp/code/trellis2mlx/.venv/bin/python scripts/head_fit.py
```

Open `runs/head-model/AME-head.blend` for the joined mesh and the two separate eye globes. In the same directory,
`fit-sheet.png` shows the native overlays, the eye-midline comparison and the scored head masks.

Audit the saved file and render the shaded review of the facial form:

```sh
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/head_audit.py
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/head_review.py
/Users/tp/code/trellis2mlx/.venv/bin/python scripts/head_sheet.py
```

`head_audit.py` reopens `AME-head.blend` and asserts one connected all-quad mesh with no non-manifold edges,
no degenerate faces, no self-intersections, mirror error under 1e-3 cm, every accepted body face below the
153 cm neck ring preserved, and both eye guides clear of their sockets. It writes `audit.json`, which also
records lower-face half-widths and the most anterior midsagittal depth at sampled heights, for before/after
comparison of the form itself.

`head_review.py` renders front, three-quarter and profile in soft studio lighting, as neutral clay and as a
simple skin tone, through one shared world box (24 cm wide, 152-178.4 cm). `head_sheet.py` cuts that same box
out of each registered plate - frontal plates on their annotated anatomical midline, profiles on native
registration - so `review/shaded-review-sheet.png` compares like with like against `bald-head.png`,
`head-front-1.png`, `head-front-2.png`, the body side plate and `head-side.png`. These are framing-matched
comparisons of an orthographic render against perspective portraits, not a camera solve.

Appending `-- --into baseline` renders the same rig into `review/baseline/`; with that present `head_sheet.py`
also writes `review/before-after-sheet.png`. Use it to compare a sculpt change against an earlier builder.
