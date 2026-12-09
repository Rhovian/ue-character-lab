# ue-character-lab

UE 5.8 project with two roles (see Project AME's ROADMAP §0):

- **Gameplay prototype:** GASP (CharacterMovementComponent path) plus the stand-in engineer, Mechanic Girl, in
  greybox test levels. This is where combat, drone, and interaction mechanics are explored before they are
  brought into the island in ue-forest.
- **AME character-art track:** Blender-based reference, blockout, head, MPFB base and rig work, below.

Only the Niles lead drives the editor (`scripts/editor.sh`, `scripts/editor-py`, `scripts/editor-mcp`, ported from
ue-forest). The earlier TRELLIS image-to-3D experiment and the MetaHuman head fitting built on it are retired and
removed.

Python tooling uses this repository's own environment (Python 3.11, `pyproject.toml`):

```sh
uv sync
```

## Checks

No CI is configured. Run these focused checks before handing changes back:

```sh
uv run python -m unittest discover -s tests -v
ruff check .
bash -n scripts/editor.sh
```

CharacterLab has a minimal runtime C++ module, `AME`, with game and editor targets for UE 5.8.
After C++ changes, the **lead only** runs:

```sh
scripts/editor.sh restart
```

This saves and closes the editor, builds `CharacterLabEditor Mac Development` for arm64 with
`-NoHotReload`, and reopens CharacterLab. For a build without reopening, use `scripts/editor.sh build`
with the editor closed. A failed close or build stops the restart.
Confirm `AME` loads and inspect `Saved/Logs/CharacterLab.log` for errors. Start `DefaultLevel` PIE and verify
the controlled pawn is `SandboxCharacter_CMC`: `DDCvar.PawnClass` defaults to `0` in `DefaultEngine.ini`.
Mechanic Girl is the default visual (`DDCvar.VisualOverride 0`); use "next visual" if it has been changed.
Walk, run, sprint, crouch and traverse a `LevelBlock_Traversable`; see the verified results and known
purchased-pack load error in `docs/a00-baseline.md` §5.
The offline checks do not verify module loading or locomotion.

## Conventions

`ruff.toml` uses ue-forest's 120-column convention; `.gitignore` carries its Python/macOS/Niles exclusions.
`.uasset`/`.umap` use LFS attributes. The lead configures local LFS storage before saving them; no git config has
been set by setup.

## Gameplay animation tools

See [Mechanic Girl animation iteration](docs/a10/animation-iteration.md) for the Grip panel,
Animation Transitions, approval and save steps, and PIE checks.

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
uv run python -m unittest tests.test_blender_reference -v
```

## AME body blockout

With the Blender reference scene built, run the cage builder and the CPU fit comparison in order.

```sh
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/blender_body.py
uv run python scripts/body_fit.py
```

Open `runs/body-blockout/AME-body.blend` for the connected, mirrored-and-applied quad mesh.
Its appended reference scene uses the original unmirrored body-side profile so AME faces −Y.
`fit-sheet.png` in the same directory shows all three overlays and the scored masks. `fit.json` records IoU and
signed model-minus-reference widths on visible pixels in 2 cm bands. Side scores exclude both sets of arms.

## AME quad head

With `runs/body-blockout/AME-body.blend` available, run the head build and the head-fit report in order.

```sh
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/blender_head.py
uv run python scripts/head_fit.py
```

Open `runs/head-model/AME-head.blend` for the joined mesh and the two separate eye globes. In the same directory,
`fit-sheet.png` shows the native overlays, the eye-midline comparison and the scored head masks.

Audit the saved file and render the shaded review of the facial form:

```sh
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/head_audit.py
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/head_review.py
uv run python scripts/head_sheet.py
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

## MPFB anatomical base smoke test

MPFB 2.0.18 and the CC0 MakeHuman system-assets pack are pinned in
`third_party/mpfb.json` (official sources, licences and verified archive SHA256s).
Archives stay under ignored `runs/mpfb-base/downloads/`. Install the extension using Blender's
`--command extension install-file -r blender_org -e <zip>`, then the assets with
`bpy.ops.mpfb.load_pack(filepath=<absolute-pack-zip>)` in background Blender.

```sh
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/mpfb_base.py
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/mpfb_base.py -- --audit
/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python scripts/mpfb_review.py
uv run python scripts/mpfb_sheet.py
```

This starts from complete MPFB defaults, changes only gender to female (0.0), adds separate
eyes/teeth/tongue meshes, and scales the evaluated body surface uniformly to 176.784 cm.
Helpers and separate assets are excluded from height measurement. The original reference scene's
side faces +Y: the incoming base turns 180° once; frontal reference planes and cameras turn with it
to agree with that profile. The saved file is `runs/mpfb-base/AME-mpfb.blend`; `audit.json` records
the reopened scene's versions, objects, visible topology, height and facing. `review/body-sheet.png`
and `review/head-sheet.png` compare neutral clay against registered plates. The quarter view shows
projected front/side planes, rather than a recovered quarter-view reference. No fitting or rigging is applied.

## MPFB anatomical fit to AME

With the smoke base built, fit the base to the references in two stages. Everything below is CPU
only; no Unreal, no inference. Cache the reference masks once, then fit, then score the renders
with the project's own measuring tools and compose the review sheets:

```sh
PY="uv run python"
BL="/Applications/Blender.app/Contents/MacOS/Blender --background --python-exit-code 1 --python"
$PY scripts/mpfb_prep.py
$BL scripts/mpfb_fit.py -- --stage both --rounds 8
$PY scripts/body_fit.py --dir runs/mpfb-fit/body
$PY scripts/head_fit.py  --dir runs/mpfb-fit/head
$BL scripts/mpfb_review.py -- --blend runs/mpfb-fit/AME-mpfb-fit.blend --out runs/mpfb-fit/review
$PY scripts/mpfb_sheet.py --dir runs/mpfb-fit/review
```

`mpfb_fit.py -- --apply runs/mpfb-fit/weights.json --stage none` rebuilds the same character from
MPFB defaults and re-renders without fitting; that JSON plus this script is the whole character.

**What is fitted.** Stage 1 moves seven MPFB macro values, 39 bounded body morph weights and two
A-pose rig angles; stage 2 moves 67 bounded facial morph weights. Gender stays 0.0 (female) and
race stays at the MPFB defaults: the references do not constrain them, so the optimiser may not
trade likeness against them. Weights are normalised morph weights, not centimetres. A signed
parameter drives the `-decr`/`-incr` halves of one category and a sided parameter drives the
`l-`/`r-` targets together, so the result stays mirror symmetric. Topology is untouched: the fit
only sets shape-key values, macro values and pose-bone rotations.

**Pose, not sculpt.** The A-pose is a live pose on MPFB's built-in `game_engine` rig (UE bone
names), not baked geometry: `upperarm_l/r` swing in the frontal plane and `thigh_l/r` adduct, with
`foot_l/r` counter-rotated so the soles stay flat. The rig is refitted to the morphed joint cubes
on every evaluation, so the pivots follow the shape. The base therefore stays rig-friendly; nothing
is applied as rest pose.

**Objective.** `scripts/mpfb_objective.py` is numpy-only so the same code runs inside Blender and
in the tests. The body objective is the squared `body_fit.py` band-width errors and the chin,
shoulder, crotch and knee heights, each divided by its own annotation uncertainty from
`references/manifest.json`, plus the silhouette miss on front, side and rear and a ridge towards
the MPFB default. Band widths have no stated uncertainty, so each uses two reference pixels of
edge uncertainty per side, halved for paired legs. The face objective is the squared `head_fit.py`
landmark errors on the bald plate and the two body plates, midline-aligned on the frontal plates,
plus the bald-head silhouette miss. Only the bald plate annotates facial uncertainty; the body
plates reuse those pixel figures, which makes a landmark there looser in centimetres by the ratio
of the plate scales. The face ridge is ten times the body's and facial weights are bounded at 0.5:
sixty weights against thirty annotated points will otherwise hit every landmark and distort
everything in between, which measures right and reads wrong.

**Measurement.** The optimiser rasterises the evaluated mesh with a non-zero winding scanline fill
instead of rendering, because Cycles is far too slow for a loop; a closed surface projects to
winding zero, so only camera-facing triangles are filled, and *every* cut is therefore capped shut
before rasterising - an open boundary loses the away-facing fringe behind it. Side scoring deletes
the arm vertices (rig weight above 0.5), because both of AME's reference arms hang over the profile
and `body_fit` marks them unobservable. The uniform scale is re-normalised to 176.784 cm
scalp-to-sole on every evaluation. The head plates are scored over a frozen head region cut on a
mandible cone rising from the chin to the ear base, which is what the bald plate shows; a cut in
depth alone keeps a slab of neck at full width across the chin line. The frontal head silhouette
is scored on the annotated midline, like `head_fit`'s `midline_iou`: the frontal plates' midline is
1.09 cm off the symmetry plane, and scoring the overlap where it falls pays a mirror-symmetric
model to grow sideways instead. The side cameras sit at -X so their renders land in the unmirrored
reference plate's pixel coordinates; `head_fit.py` plates now carry a fourth element, the sign of
the camera's image-right axis.

Outputs are under ignored `runs/mpfb-fit/`: `AME-mpfb-fit.blend`, `weights.json`, `fit-report.json`
with before/after numbers and any parameter resting on a bound, `body/` and `head/` with the
plate-framed renders plus each tool's own `fit.json` and `fit-sheet.png`, `body-before/` and
`head-before/` with the same scores for the unfitted defaults, and `review/` with the
front/side/rear/three-quarter clay-over-plate body sheet and the shaded head sheet. The rasterised
and rendered scores agree to the fourth decimal on front and rear; the side differs by about 0.02
IoU because the render leaves the shoulder holes open where the rasteriser caps them.

Focused CPU-only check:

```sh
uv run python -m unittest tests.test_mpfb_fit -v
```
