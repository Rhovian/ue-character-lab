# Core #16: lead editor/build request

Worker stays offline. The lead reports Core #17 built green at `9212b89`; the route-feedback follow-up
has not been built/runtime-tested. This worker has run no PIE, binary authoring or device tests.
Use branch `pkg/core/16-gas-foundation`; exact frozen source SHA goes in the Niles report.
Dependencies: A10 rebind of `CanAttack`/`ApplyHit`, A20 rebind of the native drone/ASC interfaces.
Core alone has no compile-time dependency on either package's source. Review follow-up extends
IAMEDroneControl with GetCommandRange (override observed at A20 `8a99d19`). A20 must also apply the operator's
engineer-defeat direct-control exception before the affected runtime checks. NavigationSystem is public for
A20's ground-navmesh queries with engineer agent context/complete-path validation; no AIModule was requested.
Keep CollisionsManager public for A10's ACF
blade trace classes and Core's game-mode collision master (transitive ACF AscentGASRuntime/AscentTeams).

## Slot and reservations

Only the lead drives the separate editor checkout. Follow the existing source review/build-batch and
`editor/core/16-gas-foundation` asset-session procedure. Verify local LFS backup before saves.
Request these exact Core paths, all `.uasset`:

- `/Game/AME/Core/BP_AMEGameMode`
- `/Game/AME/Core/BP_AMEPlayerController`
- `/Game/AME/Core/Input/IMC_DroneCommands`
- `/Game/AME/Core/Input/IMC_DroneFlight`
- `/Game/AME/Core/Input/IA_DroneRadial`
- `/Game/AME/Core/Input/IA_DroneSelect`
- `/Game/AME/Core/Input/IA_DroneMove`
- `/Game/AME/Core/Input/IA_DroneLift`
- `/Game/AME/Core/Input/IA_DroneLook`

References requiring A10's coordinated asset slot (Core does not author them):
`/Game/AME/Engineer/BP_Engineer_CMC`, `/Game/AME/Engineer/Input/IA_EngineerLight`,
`/Game/AME/Engineer/Input/IA_EngineerHeavy`, `/Game/AME/Engineer/Input/IMC_EngineerCombat`, and
`/Game/AME/Combat/Fixtures/BP_TrainingTarget`. A20 supplies its drone fixture and StateTree assets.
The lead alone owns `/Game/AME/Test/L_Greybox` and records any saved actor/external-actor paths.
Do not write `DefaultLevel`, `PC_Sandbox`, `GM_Sandbox`, GASP or purchased assets.

## Reproducible M1 authoring slot

The non-animation Core asset steps below are now implemented by `scripts/unreal/core_assets.py` on
`editor/core/m1-assets`, based on integration `78c9437`. The lead runs
`scripts/editor-py scripts/unreal/core_assets.py` after A10's slot and before A20's slot. See
[m1-assets-audit.md](m1-assets-audit.md) for the regenerated stub/property audit, save whitelist, prerequisites
and remaining runtime registration hookup. No worker has executed the editor script.

## Original manual authoring reference

The following records the original editor UI/Blueprint plan; the script/audit above supersede it for asset creation.
Audit basis (read-only, 2026-11-30): `/Users/tp/code/ue-character-lab/Intermediate/PythonStub/unreal.py`
and the installed UE 5.8 headers. New AME reflected classes cannot appear in the old stub before the first
successful build: compare regenerated metadata with the named UPROPERTY/UFUNCTION declarations before
using them in any later editor automation. Do not substitute direct instance property writes for defaults.

| Requested edit | Audit and editability |
| --- | --- |
| Input action Value Type, Consume Input, Accumulation Behavior | Stub `InputAction` line 471299; `InputAction.h` `ValueType`, `bConsumeInput`, `AccumulationBehavior` are EditAnywhere. Action data asset defaults, not a pawn instance. |
| Mapping rows and modifiers | Stub `InputMappingContext` line 471440, `EnhancedActionKeyMapping` 115949 onward. Use UI mapping rows (UE 5.8 DefaultKeyMappings), not deprecated `mappings` assignment. `InputModifierNegate` 471657 X/Y/Z and `InputModifierSwizzleAxis` 471884 Order are read/write; `InputModifierScalar` 471772 Scalar and `InputModifierDeadZone` 471568 thresholds/type are read/write. `InputModifierScaleByDeltaTime` 471805 exists and has no extra properties. |
| Game mode pawn/controller/HUD defaults | Stub `GameModeBase` 606641; `GameModeBase.h` `DefaultPawnClass`, `PlayerControllerClass`, `HUDClass` are EditAnywhere. Set on new child CDO only. |
| Greybox GameMode Override | Stub `WorldSettings` 626919 `default_game_mode`; `WorldSettings.h` `DefaultGameMode` is EditAnywhere. Lead owns this level write. |
| Actor replication | Stub `Actor` editor property `replicates`; use pawn/fixture Class Defaults. Required for component/attribute replication. |
| Core component settings | `AMEPlayerControlComponent.h` contexts/actions/ability classes and `AMEAbilitySystemComponent.h` initial maxima/team/startup abilities are EditDefaultsOnly. Set component templates in new child Blueprints; do not write instances. |
| Runtime registration/commands/damage | New declarations in `AMEPlayerControlComponent.h` and `AMEGameplayLibrary.h`: BlueprintCallable with server guard. Use `RegisterDrone` after both actors BeginPlay on authority. Never write Engineer/Drone references, health or flight state directly. |

1. After the lead's build window, create `BP_AMEPlayerController` as a child of `/Game/Blueprints/PC_Sandbox`.
   Add one `AMEPlayerControlComponent`. Preserve inherited camera/controller graphs and EnhancedInput setup.
   Create `BP_AMEGameMode` from `AAMEGameMode`, whose native default subobjects include the collision master
   and whose HUD class defaults to `AAMEHUD`. Select the project controller and A10 engineer classes.
2. In the A10 engineer slot, add one shared ASC, enable pawn replication, set TeamId=0, startup abilities to
   A10 light/heavy native classes, initial max health=100. Keep `GetMesh()` as hidden mannequin and A10's
   always-refresh-pose setting. Passive training target gets one shared ASC, replication, TeamId=1.
   A20 adds its shared ASC natively, returns it through IAbilitySystemInterface, and defaults to TeamId=0.
   Set health/energy maxima on component defaults if tuning differs; startup current values equal maxima.
3. Configure the controller component's CombatContext/LightAction/HeavyAction to the three A10 paths above,
   and LightAbility/HeavyAbility to A10's native ability classes. Core does not duplicate A10 input assets.
4. Create Boolean `IA_DroneRadial`, Axis2D `IA_DroneSelect`, Axis2D `IA_DroneMove`, Axis1D `IA_DroneLift`,
   Axis2D `IA_DroneLook`. No hold/pulse triggers: radial uses Started/Completed/Canceled; combat once per
   Started; movement/look/select use Triggered. Set Select Consume Input=false; all others true.
   Move and Lift use Cumulative accumulation, so opposite keys cancel and diagonals combine.
5. `IMC_DroneCommands`: Radial = keyboard V and gamepad D-pad Down. Select = Mouse XY 2D and gamepad
   Right 2D Axis, with stick dead zone 0.2–1. Selection is based on the latest direction above the dead zone;
   left follows, right repositions, either vertical sector takes direct control. During flight, release returns.
   Verify V/D-pad Down are free in the actual GASP setup before saving; if they conflict, record the replacement
   key in evidence. Core installs this context at priority 20 with non-consuming Select; opening the menu
   temporarily suppresses controller look, and release/cancel/cleanup balances that suppression.
6. `IMC_DroneFlight`: Move = W/S swizzled YXZ (S negated), A/D along X (A negated), gamepad Left 2D Axis
   with 0.2–1 dead zone. Lift = Space +1 / Left Ctrl -1, gamepad Right Trigger Axis +1 / Left Trigger Axis -1.
   Look = Mouse XY 2D; gamepad Right 2D Axis with dead zone, Scalar 90 and Scale By Delta Time on the gamepad
   row only (degrees/sec proposal). Verify pitch direction with the operator. Assign DroneContext to this
   asset, CommandContext to Commands. Flight exists at priority 10 only during direct possession; combat at
   priority 1 only outside flight. Keep GASP context intact. Ensure Menu Select receives input before Flight
   Look consumes it; verify no duplicate flight/look handlers from inherited PC_Sandbox graphs.
7. Place the drone fixture within A20's configured `CommandRange` of the engineer's follow point:
   engineer location + yaw-rotated `FollowOffset` (use the actual drone tuning, not camera distance).
   Leave a margin inside the range; the default is 3000 cm. `InitializeFlight` rejects setup outside this
   range, so `RegisterDrone` then returns false. After engineer possession and both actors' BeginPlay,
   get the controller's Core component on authority and call `RegisterDrone` with that specific server fixture.
   Use a level Blueprint reference or the existing package fixture initialization, never a client-supplied actor. Assert true. RegisterDrone is setup, not an RPC.
   Only change greybox World Settings to BP_AMEGameMode. No whole-level regeneration is needed.

## Build and runtime acceptance

Prerequisites: source and dependencies reviewed; intended Core/A10/A20 SHAs in lead checkout; editor closed
or safely handed back; port 8000 available; exact above paths reserved; no unrelated dirty assets.
The lead runs `scripts/editor.sh restart` once for the batch (full UBT, no hot reload/Live Coding).
On failure preserve output/log and diagnose before any retry. Record engine/module load results and SHA.

Then run each case in standalone/listen-server PIE and with an owning client plus a simulated observer where
relevant. Capture a small log/table under ignored `runs/core/16/` including each assertion/observation.
Use only authority-side Blueprint fixture events to invoke trusted damage and registration, not client targets.
Timebox each PIE session to 120 seconds, stop PIE after each case or on errors, and save no throwaway runtime
fixture mutations. A normal short operator input session may be separately scheduled and recorded.

- README DefaultLevel smoke: AME loaded; CMC mannequin with Mechanic Girl; walk/run/sprint/crouch/traverse.
  This checks the untouched baseline. Repeat locomotion on the project engineer in greybox to check the overlay.
- ASC: exactly one per pawn; Health/MaxHealth and Energy/MaxEnergy agree server/client after initial replication.
  Before vitals arrive, CanAct=false and IsDefeated=false unless an actual defeat tag is already replicated.
  `AbilityActorInfo` owner/avatar are pawn; mesh is `ACharacter::GetMesh()`. Check before and after handoffs.
  Owner can request A10 abilities; only server grants/executes and traces. Client calling ApplyDamage returns false.
- Damage: source team0, target team1 with Health=100. Unblocked 40 leaves 60; Blocking tag + 40 at default .05
  leaves 58. Friendly/self/invalid-source hits leave health unchanged; chip overrides 0 and 1 give 0 and 40.
  A target-side GAS application veto returns false. Two lethal server hits yield exactly one OnDefeated event,
  State.Defeated on server/owner/observer, Health=0, attack rejection, and canceled active abilities. Lower max
  health/energy through a trusted GE and verify current clamps; healing a defeated actor does not revive it.
- Input: mouse/keyboard and gamepad each trigger one light/heavy activation per press. Ordinary look and movement
  work while menu closed. Hold command → visible labels/highlight → select each direction → release sends only
  the chosen enum. Cancel and release restore look; an existing ignore-look state stays ignored. No flight mappings
  consume engineer locomotion. Returning removes flight input; no duplicate controller/GASP look or movement.
- Drone: RegisterDrone true; Follow and Reposition arrive at A20's existing validated entry points. Reposition
  derives from server view and clamps to the current A20 GetCommandRange sphere centered on the drone,
  1 cm inward. Test near hits, distant geometry and open sky with camera and drone offsets, plus a non-default
  A20 CommandRange: RequestReposition must accept the projected point and distance from drone must be below
  the advertised range. Invalid/non-positive ranges produce no command. No client actor/destination RPC exists.
  Direct stops autonomous steering, stops/crouches engineer and holds even when crouch cannot fit. Test initially
  standing and already crouched, non-default movement state, and a crouch-denied case. Return possesses engineer,
  restores saved mode/crouch intent, removes only Core's cover tag contribution and explicitly RequestFollow.
- Failure/loss: drone already controlled rejects direct without changing engineer state; forced possession failure,
  external unpossession, drone defeat and drone destruction during flight all restore the live engineer safely.
  On engineer defeat during direct flight, retain the same live drone/controller possession on server and
  owning client, remove cover/restore the engineer's saved state, continue direct flight/look, and reject Return
  to the defeated engineer. Check repeated Return and later drone loss without reviving/possessing the engineer.
  Repeat with drone defeated/disabled too: the keep-control exception must not apply. Engineer destruction or
  external unpossession retains safe recovery without possessing an invalid engineer. Cover/look state clears on controller cleanup without Possess/UnPossess/RequestFollow or a new PossessedBy event.
  Drone loss/defeat and external unpossession recover by the next authority Tick (A20 already gates/stops
  autonomous flight against a non-live pair); failed Possess is checked synchronously. A20 must distinguish
  responsible direct flight after engineer defeat from autonomous commands that still need the live pair.

Operator playtests remain separate: engineer locomotion/attack feel, readable radial controls with both devices,
direct drone flight around obstacles, return while standing/crouched, engineer defeat while staying in the
live drone, the retained AAMEHUD radial feedback, and drone loss/cover fallback. Build,
agent runtime observations, cross-family review and operator acceptance must be recorded independently.

## Route-failure HUD follow-up (base 9212b89)

Core #17 was built green by the lead; this new C++ interface/HUD delta is not covered by that build.
A20 must implement `GetRouteFailureText() const`, return empty text for RouteFailure=None, and remove its
GEngine screen messages while retaining replicated reasons/logs. No new asset/property writes are needed.
After the reviewed source build, check a registered drone on server and owning client: trigger a route failure
with the radial closed and see its A20-provided text at bottom left; open the radial and see both the failure
and radial labels; trigger a different reason and see it replace the old text; obtain a valid route/clear the
reason and see the message disappear. Repeat after direct possession/return, and destroy the drone to confirm
no stale feedback. In a multi-controller session, each HUD must reflect only its registered drone. There must
be no duplicate GEngine screen messages. Record tested Core/A20 SHAs and actual observations under runs/core/16.
