# Agent rules

This repository has two roles. Read Project AME's ROADMAP §0 for the current phase, and `docs/a00-baseline.md` for the baseline, decisions and per-package ownership.

1. **Gameplay prototype (exploration phase).** GASP plus the stand-in engineer (Mechanic Girl), in greybox test levels built from GASP's Level Prototyping kit. Combat, drone, and interaction prototyping happens here, not in ue-forest.
2. **AME character-art track.** Blender reference, blockout, head, MPFB base and rig work under `scripts/`, with outputs in ignored `runs/`.

## Rules

- Use GASP's CharacterMovementComponent path only. Mover is not used; do not build on the Mover sandbox content. Keep the Mover, ChaosMover, MoverExamples and NetworkPrediction plugins enabled: shared CMC-path GASP assets (`SandboxCharacter_CMC_ABP`, `AC_TraversalLogic`, `AC_SmartObjectAnimation`, the smart-object StateTree tasks, `BP_NotifyState_OverrideMovementMode`) still contain Mover branches and break without them. Removing Mover is a separate editor job: cut those branches first, then delete the Mover-only assets, then disable the plugins.
- Keep greybox levels simple. They are tools for judging feel, not content.
- Melee characters share one core; follow [the shared melee core](docs/core/melee-core.md). Every melee contact goes through `UAMEMeleeComponent::Strike` and a contact table. Do not apply melee damage, sound, effects, camera shake, rumble, hitstop, knockback, a hit reaction or a guard phase beside it, and put behaviour two characters need in Core, not in one character's class. An enemy is an AI on the shared components: it presses attack and holds guard through the same calls player input makes and never implements a swing, a contact test, a guard or a reaction of its own.
- A new combat state, outcome or reaction ships in the same change with its full contact feedback and a blended presentation on every character that can show it. Nothing visible hard-cuts between poses. Do not hand back a bare version and list the missing feel as a caveat.
- Name assets, classes and actors for what they are. Package and milestone codes (`A10`, `A11`, `M1`) stay out of names; they belong in branch names, issues and docs.
- Keep generated artifacts in ignored `runs/`. Keep reference-image hashes in `references/manifest.json` tracked; the images themselves stay local.
- For authored animation handoffs into GASP or bringing up another stance set, load the repo’s Niles skill with `niles agent skill animation-handoff`. Run its PIE tools from the owning editor worktree.
- Implement gameplay and animation playback in the native runtime module and Unreal assets. Use editor modules for artist-facing tools and Python for asset authoring, diagnostics and offline checks.
- Python tooling runs in this repo's own environment (`uv sync`, then `uv run python …`). Blender-side scripts run in Blender's Python. Follow README Checks. Use Ruff's 120-column convention.
- Only the Niles lead opens, connects to, drives or closes the Unreal editor, including `editor.sh`, `editor-py` and `editor-mcp`. Workers must not run UnrealEditor or contact its MCP server. Workers may edit scripts and run offline tests with private mocks.
- There is one editor and one MCP listener at 127.0.0.1:8000. Do not open CharacterLab while ue-forest owns that listener.
- Use CharacterLab.uproject with UE 5.8. Its minimal runtime C++ module is AME, with game and editor targets.
- Do not change git config or LFS endpoints; the lead configures the local LFS backup before saving UE binary assets.
- The TRELLIS image-to-3D experiment and the MetaHuman head fitting built on it are retired and removed. Do not resume them.

## Parallel work

Follow [the procedure](docs/parallel-workflow.md) (operator approved, 2026-11-30).
Commit/push/merge/issue-close/spawn approvals remain case by case; there is no standing authorization.

- Merge package PRs into `mechanic-girl-stand-in`; the operator decides promotion to `main` after A10 and A20
  have demonstrated that the setup works.
  Each issue uses `pkg/<package>/<issue>-<slug>` and a separate worktree; packages are `a10`, `a11`, `a20`, `a21`,
  `a30` or `core`. A40 stays in ue-forest under its workflow. Never run parallel workers in one checkout.
- Mirror branch names in sibling worktrees, such as `../ue-character-lab-worktrees/pkg/a20/<issue>-<slug>`.
  Record branch, base SHA, file/asset ownership, interfaces and acceptance checks in the dispatch brief.
- Open a PR into the integration branch for each issue; only the lead merges. Use draft PRs for unfinished work.
  Include exact checks/results, editor evidence, binary paths, dependencies and remaining verification.
- Every PR needs review by a model from a different family than its substantive author(s), including the lead.
  Record author/reviewer family and reviewed SHA; another model/version of the same family does not qualify.
  Review all changed content, including docs and binary evidence. No suitable reviewer means the PR waits.
- Use at most three review rounds: full review first, then changed material and unresolved findings.
  After round three the lead rules on remaining findings; recorded operator decisions remain binding.
  Material changes after review need review of that delta before merge.
- Workers run the README's offline checks and use private mocks; they never run UBT or editor tooling.
  Request editor runs from the lead with branch/SHA, prerequisites, script, expected outputs and acceptance criteria.
  Audit every requested Unreal API and property write against the local stub and property metadata first.
- The lead uses a separate editor checkout, owns its queue and announces run/build windows; workers stay offline.
  Only one editor slot exists across CharacterLab and ue-forest. Never switch checkout/branch beneath a live editor.
- A PR merges once review passes; the lead builds/checks merged work in batches, marking it verification-pending.
  Only the lead runs a full `scripts/editor.sh restart` after C++ changes; do not use hot reload or Live Coding.
  A failed batch pauses further merges until fixed. Diagnose with status/logs; identify the failing change before retrying.
- After restart, the lead checks AME loading, the README's CMC/Mechanic Girl smoke test and each affected package.
  Record the tested integration SHA and per-package results; queue no dependent editor checks against a failed build.
- Follow the unchanged [#11 ownership table](docs/a00-baseline.md#per-package-ownership-11-operator-approved).
  The lead alone saves the level file; packages own only their allocated actors/assets, including external actors.
  Never resolve binary conflicts by merging bytes or choosing ours/theirs without the owners' explicit reconciliation.
- Only the lead authors/saves Unreal assets in scheduled slots; package workers supply scripts and review evidence.
  Workers reserve exact `.uasset`/`.umap` paths before a slot; the lead enforces reservations through recorded handback.
  Keep asset saves on the owning package's branch through the procedure's editor-session handback.
- Keep `.uasset`/`.umap` in LFS; the lead verifies the configured local backup before asset saves and pushes.
  Workers never change git config/LFS endpoints. Stage named paths, including required external-actor/redirector changes.
  Do not sweep another package's files into a commit. Purchased packs and GASP remain untouched.
- Requests that touch Core go to the lead. If two packages need Core, the lead agrees one shared interface and owns
  one Core PR; dependent package PRs declare that dependency and update after it lands. No competing Core patches.
- Each package brief lists exactly what the operator play-tests at each milestone. A merge is not acceptance.
  Record lead-run evidence, cross-family review and operator results separately; never claim an unrun playtest passed.
