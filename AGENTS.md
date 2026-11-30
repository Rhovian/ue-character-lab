# Agent rules

This repository has two roles. Read Project AME's ROADMAP §0 for the current phase, and `docs/a00-baseline.md` for the baseline, decisions and per-package ownership.

1. **Gameplay prototype (exploration phase).** GASP plus the stand-in engineer (Mechanic Girl), in greybox test levels built from GASP's Level Prototyping kit. Combat, drone, and interaction prototyping happens here, not in ue-forest.
2. **AME character-art track.** Blender reference, blockout, head, MPFB base and rig work under `scripts/`, with outputs in ignored `runs/`.

## Rules

- Use GASP's CharacterMovementComponent path only. Mover is not used; do not build on the Mover sandbox content. Keep the Mover, ChaosMover, MoverExamples and NetworkPrediction plugins enabled: shared CMC-path GASP assets (`SandboxCharacter_CMC_ABP`, `AC_TraversalLogic`, `AC_SmartObjectAnimation`, the smart-object StateTree tasks, `BP_NotifyState_OverrideMovementMode`) still contain Mover branches and break without them. Removing Mover is a separate editor job: cut those branches first, then delete the Mover-only assets, then disable the plugins.
- Keep greybox levels simple. They are tools for judging feel, not content.
- Keep generated artifacts in ignored `runs/`. Keep reference-image hashes in `references/manifest.json` tracked; the images themselves stay local.
- Python tooling runs in this repo's own environment (`uv sync`, then `uv run python …`). Blender-side scripts run in Blender's Python. Follow README Checks. Use Ruff's 120-column convention.
- Only the Niles lead opens, connects to, drives or closes the Unreal editor, including `editor.sh`, `editor-py` and `editor-mcp`. Workers must not run UnrealEditor or contact its MCP server. Workers may edit scripts and run offline tests with private mocks.
- There is one editor and one MCP listener at 127.0.0.1:8000. Do not open CharacterLab while ue-forest owns that listener.
- Use CharacterLab.uproject with UE 5.8. Its minimal runtime C++ module is AME, with game and editor targets.
- Do not change git config or LFS endpoints; the lead configures the local LFS backup before saving UE binary assets.
- The TRELLIS image-to-3D experiment and the MetaHuman head fitting built on it are retired and removed. Do not resume them.
