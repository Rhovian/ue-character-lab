# Parallel workflow

Status: operator approved, 2026-11-30. Follow the rules in [AGENTS.md](../AGENTS.md#parallel-work).
Approvals to commit, push, merge, close issues or spawn agents remain case by case; no standing authority is
imported from ue-forest. The current dispatch's authorization applies. Only the lead drives the editor.

## Integration and dispatch

Merge package PRs into `mechanic-girl-stand-in`, which contains the accepted prototype foundations.
The operator decides promotion to `main` later, once A10 and A20 have demonstrated that the setup works.
Do not maintain two competing integration targets or retarget package PRs silently.

The lead dispatches one issue per branch, `pkg/<package>/<issue>-<slug>`, from a recorded integration SHA.
Examples: `pkg/a10/12-dagger-chain`, `pkg/a20/13-flight`, `pkg/core/14-ability-interface`.
Mirror that name in a sibling worktree, for example `../ue-character-lab-worktrees/pkg/a20/13-flight`.
Use numeric issue IDs without `#` in paths. A21 can have its own branch but shares Drone ownership with A20:
the lead must allocate distinct asset files or serialize their binary work. A40 runs in ue-forest and follows
that repository's integration policy; do not create an A40 asset branch in CharacterLab.

A dispatch records the owner/package, base SHA, allowed source/content paths, exact existing binary paths,
owned greybox actors, proposed new assets, Core/dependency PRs, interface contracts and observable acceptance
checks. Each package brief lists exactly what the operator play-tests at each milestone; there is no blanket
ue-forest look/sign-off policy. Use the [agreed ownership table](a00-baseline.md#per-package-ownership-11-operator-approved) without
adding assignments. Shared build targets, module/plugin declarations and project configuration changes that
affect several packages are coordinated by the lead; this does not reassign the table's package directories.
This workflow is not the A10/A20/A40 dispatch briefs themselves.

Workers edit text and run the documented offline checks in their worktrees. Keep `runs/` and generated UE
directories local/ignored; do not use generated Binaries/Intermediate from another worktree as build evidence.
No worker/reviewer opens any project in Unreal or probes the live MCP endpoint.

## PR and review

Open each issue's PR against the integration branch, naming the package and concrete behavior changed.
The description states ownership, dependencies, exact offline checks/results, changed binary paths and editor
evidence. Mark missing runtime/visual/network checks explicitly. An open draft PR can carry an editor request;
it does not imply that the checks have passed. Use task authorization for commits/pushes/PR creation; only the
lead merges, with approval for that action remaining case by case.

The lead commissions a reviewer from a different model family than each substantive author, including a lead
who coauthored the change. Record the actual model/family and reviewed commit SHA, not just a role label.
Two GPT versions, for example, are the same family; GPT and Claude are different families. A binary author
counts as an author. If multiple authors require multiple eligible reviews, record that coverage explicitly.
Reviewer access to files/captures does not grant editor access. Missing reviewer availability blocks merge
until a suitable review is available.

Every PR, including documentation and asset-only PRs, receives review. Review code and contracts directly;
review binaries through lead-produced property/graph exports, diffs, fixed views and runtime results as
appropriate. Screenshots cannot prove flight, timing, abilities or networking: require the corresponding
runtime checks. The lead runs short change-and-test loops for movement/combat feel and visual adjustments;
workers can prepare scripts and analyze the output. Record operator playtests separately from agent checks.

Limit review to three rounds. The first covers the whole change; later rounds cover new material and unresolved
findings. After round three the lead rules on remaining findings and records the ruling.
Recorded operator decisions remain binding; silence is not approval to depart from them.
New material changes after a reviewed SHA require review of that delta, including behavior introduced while
resolving text conflicts. Do not treat reviewer availability, the round limit or a merge as proof of acceptance.

## One editor queue and scheduled builds

The lead maintains a queue in the session's coordination record, with request ID, package, branch/SHA,
dependencies, editor-check versus C++ build requirement, map/test setup, expected duration and result paths.
Workers hand requests back through their Niles report/status, identifying missing editor evidence as blocked.
The lead records its result against the same request so the worker can continue without repeating the run.

Each editor request supplies a reproducible script or precise manual steps, required asset paths and start
state, acceptance criteria, output files, expected mutations and cleanup. Scripts must audit Unreal signatures
against `Intermediate/PythonStub/unreal.py` and check instance/template editability for every property write;
prefer the owning system's callable initialization functions to direct property edits. Tests may create only
declared project-owned fixtures; never edit purchased content. Do not save a throwaway PIE change or transient
fixture unless the brief requires it. Include a timeout and PIE cleanup for asynchronous probes.

The editor runs from a separate checkout used only by the lead; workers never use it for their own edits.
Before a slot, the lead confirms who owns port 8000 and schedules the handoff if ue-forest has it. It never
opens CharacterLab beside ue-forest. Stop PIE and complete/checkpoint the current task's owned saves before
closing; do not discard somebody else's dirty assets. Record the editor checkout's branch/SHA. A clean source
worktree does not prove the editor has no unsaved assets: inspect both before changing branches or checkouts.

PRs merge once review passes; the lead then builds and checks merged work in batches, not before each PR:

1. Queue reviewed, offline-gated C++ PRs and announce a build window and affected packages. Finish active
   editor checks first; workers continue independent offline tasks. Hold dependent editor requests.
2. Merge the ready PRs in dependency order. Record previous verified SHA, merged PR heads and batch SHA.
   Mark each merged package verification-pending; do not report its gameplay Done-when met yet.
3. With only the lead driving it, run `scripts/editor.sh restart` from the designated editor checkout.
   This saves/closes, fully builds CharacterLabEditor arm64 with `-NoHotReload`, and reopens. If a closed-editor
   `scripts/editor.sh build` is used instead, reopen only after success. No hot reload, even for `.cpp` bodies.
4. Check AME loading and logs, then the README's CMC/Mechanic Girl locomotion smoke checks in `DefaultLevel`.
   Run each affected package's acceptance checks and record SHA, commands, output and actual observations.
   Batch success does not imply that untested package requirements passed. Resume the queue on that verified base.
5. If a batch fails its build or checks, pause further merges until fixed; stop dependent editor checks.
   A failed close/build also stops the window. Inspect `scripts/editor.sh status`
   and `Saved/Logs/CharacterLab.log`; preserve the failing output and identify the responsible change.
   Fix it through its owner/PR review or explicitly revert the offending PR with the lead's task authorization;
   do not repeatedly restart blindly, reset unrelated work or silently mark the batch green.

Text/docs-only PRs do not require an editor restart. Asset-only slots require the editor but no C++ build
unless a C++ dependency changed. A source/reflection change during a slot returns to the build queue before
testing/saving dependent assets. Schedule windows by readiness, not a fixed timer: group compatible ready
changes without leaving a required check waiting indefinitely. A newly discovered blocker may justify an
announced extra window, rather than interrupting another package without notice.

## Binary ownership and editor-session handback

LFS binaries cannot be text-merged. No two packages save the same `.uasset` or `.umap`, including shared
materials, StateTrees, input assets, external actors and redirectors. Before a slot workers reserve exact
`.uasset`/`.umap` paths and actors, including dependencies that might be dirtied; the lead enforces reservations.
Packages own the #11 actors; the lead owns the
level file. One File Per Actor permits disjoint saves, not arbitrary ownership of hashed external-actor paths:
the lead records actor identity to package-path mapping and stages only the relevant files. Do not rerun a
whole-level generator that recreates another package's actors without a coordinated owner handoff.
Reservations are coordination records, not a new Git LFS lock service.

Use the following handback when a package needs asset authoring in the designated lead editor checkout:

1. The owner checkpoints its text work, freezes branch updates and reserves exact asset paths for the slot.
   The lead closes the editor and checks its separate checkout is clear of unrelated work. Never switch a
   worker's checkout or use a shared worker tree as the editor checkout.
2. Use a separate lead session branch `editor/<package>/<issue>-<slug>` based on the owner's exact frozen SHA.
   This avoids checking out the owner's already-checked-out branch in two worktrees. Respect C++ build gates
   for that tree before opening. Group slots on compatible verified source trees where possible; a different
   source tree requires its own build, not stale binaries or a presumed reusable DLL.
3. The lead authors only reserved assets, captures evidence, closes/checkpoints the slot and commits named
   paths on the session branch when authorized. Record commit SHA, changed paths, external-actor mapping,
   LFS-object/backup result and verification. The owner fast-forwards its frozen package branch to that commit;
   if it advanced unexpectedly, stop and reconcile with the owner instead of force-updating it.
4. Release reservations after the owner acknowledges the handback. The package PR includes that asset commit
   and its evidence. If rebasing onto integration changes an asset dependency, rerun the relevant editor checks.
   Session branches are temporary and can be retired after the handback under the lead's task authorization.

The lead configures/verifies the existing local LFS backup before saving/pushing binaries; workers do not
change endpoints or Git configuration. Confirm the actual local configuration rather than copying ue-forest's
endpoint or installing hooks that are absent here. Fetch required LFS objects before a scheduled editor slot.
Use CLI Git and named paths; keep the editor source-control provider off. Moves/renames/fixups include all
related deletions, additions, redirectors and references in the same coordinated PR. If a move touches another
package, obtain its ownership handoff first; never stage all of Content across active packages.

For a binary conflict, pause that asset's slot, compare both owners' intended changes and select a verified
starting version. The lead recreates the combined result in-editor, reviews/retests it and records the replacement
commit. Do not auto-resolve with ours/theirs, overwrite local LFS objects, or discard an owner's work.

## Shared Core requests

Both packages send the lead the capability they need, callers/owners, data/authority contract, dependencies
and acceptance criteria. The lead agrees a single minimal interface consistent with GAS/ACF and StateTree
decisions and owns one `pkg/core/<issue>-<slug>` PR with cross-family review. Neither package grows a private
duplicate of shared Core or edits the other's implementation. If the requests conflict with an operator
decision, record the conflict and await the operator while independent work continues.

Core lands before dependent packages merge; they update their bases and implement against the agreed contract.
The lead includes Core and ready dependents in the next build window and checks all affected callers.
If a later change breaks that contract, update the Core request and coordinate both dependents explicitly.
