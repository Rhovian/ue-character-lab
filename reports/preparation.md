# Preparation results

CPU prep completed; no 3D inference launched.

Transparent cutouts are retained for review. Conditioning PNGs use the sibling alpha-aware crop and black-premultiplication before --no-rembg.

Matte sheet: `runs/prep/matte-sheet.png` (ignored local artifact). Visual inspection: all three subjects visible; no obvious detached signature fragments in enlarged bottom-right corners.

| Source | Prepared PNG SHA256 |
|---|---|
| body-stylized.png | b551f3cd0f67e7c6de2a7142de515590827d62066e45febb9b29d42502a78b2d |
| body-stylized-realism.png | 3e7bfefd50773542c47a0a43fbea69a59601b36c0facb566ce93d2ad260bf527 |
| head.png | 6561d6ed632a7a351ab11efca6eb3c365254d95f9e1e7aedf95bb33ac7d63f57 |

A second prep invocation reported all three inputs cached, with identical hashes. Raw RGBA, model identity/hash, and preprocessing provenance are in `runs/prep/prep.json`.

Exact dry-run commands are saved in `reports/dry-run.txt`. Row 06 remains gated on a reviewed head winner; conditional commands cover seeds 42, 123 and 456.
