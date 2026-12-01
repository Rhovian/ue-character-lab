# A20 #13 — M1 source handback

Base: `745d3fcc12a490afb2a3c7e79a01248951a3e243`, branch `pkg/a20/13-drone`.
Owner: A20, only `Source/AME/Drone`, its offline test and the proposed assets below.
M2–M4 are not implemented. No binary assets changed. M1 acceptance remains pending.

## Core seam and dependencies

Final contract: Core #16 `docs/core/gas-foundation-api.md` at `c19cb91`, relayed by
lead, plus the later relayed GetCommandRange extension. ADroneCharacter implements IAMEDroneControl's flight/control methods and
IAbilitySystemInterface, and creates exactly one UAMEAbilitySystemComponent. Core owns
ASC replication, attributes, actor-info refresh and startup ability grants; Drone does not
repeat that lifecycle. Engineer ASC discovery uses Core's explicit Find lookup.

Core #16 must land first: it supplies public GameplayAbilities/StateTreeModule/
GameplayStateTreeModule dependencies and explicitly enables GameplayStateTree, in addition
to its shared symbols, including float GetCommandRange() const. No Core commits are merged into this package branch. Do not build
this branch alone. Workers cannot run UBT/editor tooling; the lead builds the combined tree.

Core owns controller/input/possession, engineer cover and shared GAS. Bind via
UAMEPlayerControlComponent on the project's PC_Sandbox child, preserving GASP:

- Server spawns `ADroneCharacter` and calls the controller component's
  `RegisterDrone(Drone)` while the engineer is possessed. It validates/registers the pair and
  calls `InitializeFlight(Responsible, Engineer)` once. Initialization sets network owner and
  starts follow. Do not directly initialize then RegisterDrone: initialization is deliberately
  one-shot. Both pawns must already have initialized, live Core ASCs.
- Server forwards human/StateTree commands to `RequestFollow` or `RequestReposition`, with
  the responsible controller. Both reject unauthorized callers and commands during direct flight.
  Reposition also rejects nonfinite or >3000 cm destinations. Boolean false is rejection feedback;
  Core must surface it. Follow also checks its actual destination range before acceptance. AI StateTree callers use that same responsible controller, never their own authority bypass.
- Core enters direct flight by validating the request, stopping/crouching the engineer and
  possessing the drone. `PossessedBy` switches to Direct and clears autonomous momentum/input.
  StateTree stays running but cannot steer in Direct. No input or time dilation changes here.
- Core routes local movement to `FlightInput(WorldInput)` each frame. Stock CMC performs client
  prediction/server correction; do not send a second movement RPC. Map local camera-yaw-relative
  horizontal input plus world Z altitude into a clamped world vector. Route look to the controller.
- Core returns by possessing the original engineer, restoring its previous crouch/movement/input
  state, then calling `RequestFollow(Responsible)` on the server. `UnPossessed` stops the drone
  in Hold first. Core handles failed possession, disconnect, engineer loss and drone destruction
  and always retains the engineer reference outside this pawn. Do not rely on drone destruction
  to deliver a return RPC. These paths require runtime evidence before acceptance.

Proposed input defaults: keyboard WASD, mouse look, Space/Ctrl altitude, Tab enter/return;
controller left stick flight, right stick look, shoulders altitude, View enter/return.
Use separate project contexts via Core; do not edit IMC_Sandbox. Core must reserve a return
binding that remains active through failed handoffs. Proposal is subject to operator adjustment.
Cover proposal: stop and request crouch in place, no navigation/cover search; if crouch fails,
hold in place. This is a hide posture for the first playtest, not collision-guaranteed cover.
Restore only state acquired by the handoff, including on failure/loss.

## Defaults and limits

CMC Flying, radius/half-height 25 cm, speed 500 cm/s, acceleration 800 cm/s²,
braking 1000 cm/s², yaw-only follow offset (-250,100,150) cm, tolerance 35 cm.
Autonomy slows toward the destination using stopping distance; CMC owns collision/sliding.
No path search, avoidance oscillation or teleport. Less than 10 cm net drone motion toward the prior target over
2 seconds enters replicated Blocked, zeroes movement and requires a fresh command.
Follow beyond 3000 cm also blocks. A walking/turning or faster engineer does not itself
consume the stall budget: motion is measured against the previous target, independent of target
translation. A physically blocked drone still times out even if the engineer keeps moving.
Judge range and the conservative geometry policy in the playtest. This is not obstacle navigation.
Direct input is free flight through CMC collision; autonomous steering never runs in Direct.
Server commands and steering require both drone and engineer Core CanAct to pass.
Client FlightInput requires local player possession and finite input, not engineer relevancy,
ASC replication readiness or replicated FlightMode arrival. Authoritative eligibility/movement
still run on the server. This also avoids a first-round-trip dead zone during direct handoff.
The server checks eligibility every pawn tick, clearing momentum and disabling CMC movement
in Hold when either ASC is missing/disabled/defeated. Once a temporary disable clears, a fresh
accepted follow/reposition command or valid direct possession restores Flying. No automatic
revival or respawn is added; defeated actors remain governed by Core's no-resurrection contract.
CameraArm uses absolute rotation and pawn control rotation, a 250 cm collision-probed arm
and 100 cm socket height; body orient-to-movement cannot swing the view around its orbit.
Net ownership is restored to ResponsibleController after UnPossessed. Any controller possession
suspends autonomy; an unauthorized controller also has movement disabled on authority.
Visuals are assigned on a child Blueprint, with no pack pawn or ABP dependency in native code.

## Lead queue: A20-M1-build and A20-M1-runtime (blocked)

Prerequisites: Core #16 implementation merged with the rebound A20 source, dependencies, cross-family
review, exact integration/tested SHA recorded, dedicated editor checkout and exclusive slot.
The lead alone runs README restart/build and CMC/Mechanic Girl baseline smoke. Preserve full
build output and `Saved/Logs/CharacterLab.log` under `runs/a20-m1/`; stop on failed build.
The rerunnable native PIE fixture below is supplied; no Unreal Python script/property write
is requested. It uses compiled C++ engine/Core APIs, not the Python stub. The remaining manual
asset authoring is required once per reserved asset set.
For the lead's manual asset work, StateTree SetStateTree and SetStartLogicAutomatically
were checked read-only against local UE 5.8 StateTreeComponent.h and
`/Users/tp/code/ue-character-lab/Intermediate/PythonStub/unreal.py:634982`.
Our `Tuning` is EditDefaultsOnly: set on Blueprint class defaults, not a placed instance.
Task `Drone` is EditAnywhere Context data, bound to the StateTree actor context, not written
onto a running task instance. Any automated authoring replacement needs its own full API and
property/instance-editability audit against the post-build stub before execution.

Requested exact binary reservations (lead must confirm no A21 overlap before saving):

- `/Game/AME/Drone/BP_ProjectDrone` → `Content/AME/Drone/BP_ProjectDrone.uasset`
- `/Game/AME/Drone/Data/DA_DroneTuning` → `Content/AME/Drone/Data/DA_DroneTuning.uasset`
- `/Game/AME/Drone/ST_DroneFlight` → `Content/AME/Drone/ST_DroneFlight.uasset`

No level/external-actor saves requested: spawn the drone transiently in PIE from Core's
fixture. Existing course geometry is reused without running build_greybox.py. Any new
Core input/fixture assets need separate lead reservations. Verify LFS backup before saves.

Manual authoring, after successful build:

1. Create UDroneTuning data asset with defaults above. Create ADroneCharacter child BP;
   set its Tuning in Class Defaults. On inherited mesh select
   `/Game/AdvancedCompanionDroneSystem/Mesh/Drone/Legacy/SKM_LegacyDrone`, with pack materials.
   Select pack `SM_LegacySkillGun` on Gun and align it visually (record transform and socket).
   Do not assign ABP_LegacyDrone. Leave animation unset for M1 static hover visual inspection;
   project animation glue is still needed if the operator wants animated M1 body/gun motion.
2. Create StateTree with StateTreeComponentSchema, actor context ADroneCharacter. One
   persistent state with AME Drone Flight task; bind Drone to actor context. Compile. Assign
   it through Autonomy's SetStateTree in BP Construction Script, while logic is not running.
   Leave automatic start off: native BeginPlay starts on authority only. Compile/save the three
   reserved assets. Confirm the task is ticking on server, not clients. Missing binding must fail.
3. In L_Greybox PIE, Core spawns the child at (4500,-1200,150), engineer at (4500,-1400,0),
   then RegisterDrone on the Core controller component while engineer is possessed. Confirm
   exactly one Core ASC on each pawn (do not add another ASC to the drone Blueprint),
   GetAbilitySystemComponent returns the drone native component, and actor info identifies
   the drone/current controller before and after possession. If those positions overlap fixtures,
   move both to clear ground in the same zone and record exact coordinates. Use the existing
   trunks labelled Trunk d40 spacing200, d60 spacing350, d80 spacing500, low overhangs
   (250 cm clear) and opening structure. Do not save transient actors or PIE changes.

Runtime record (60-second timeout per case, stop PIE after each group; stop immediately on
loss of engineer control and preserve logs; no retries that discard a failed result):

1. Follow a walking/stopping/turning engineer. Record distance, speed, mode and collision events
   at approximately 10 Hz (subject to frame rate). Reposition to clear points within 3000 cm; require stopping within 35 cm and Hold.
   Follow resumes only on explicit follow. Judge spacing, acceleration, braking and camera feel.
2. Request a point directly through a trunk/closed obstruction within range. Require Blocked
   within 2 seconds after progress stops (plus one StateTree tick), velocity zero, no teleport,
   no further movement for 5 seconds. Fresh reachable command must recover. Test range >3000,
   wrong controller and nonfinite destination with a native/Blueprint fixture: false and no state change.
3. On each device, direct-fly/turn/change altitude around each trunk band, under overhangs and
   through the opening, then return. Record continuous trajectories and collisions; a screenshot
   alone does not prove clearance. Run StateTree while Direct and assert no autonomous input.
   Require engineer walk/run/sprint/crouch/traversal after return and automatic follow restored.
4. Inspect crouch/hold behavior, blocked crouch fallback and prior-crouch restoration. Force drone
   destruction and possession failure; engineer must regain control and return binding must work.
   Operator reviews Legacy body/gun/materials; record transforms, tuning asset and requested changes.
5. Bounded listen-server/owning-client/observer pass: only responsible controller can command or
   possess through Core; observer sees flight mode, destination and movement. Late observer sees
   current persistent state. Client cannot set server command mode/destination. Check direct CMC
   prediction/corrections, return and loss. Fly >15000 cm away from engineer on a remote owning
   client so its channel closes, then keep moving/turning/ascending and returning via Core.
   Confirm input is not lost when EngineerPawn/ASC is irrelevant; repeat under handoff replication
   delay. Inspect spring-arm collision under overhangs and watch the camera during yaw/strafe;
   capture server and client logs separately. Full co-op deferred.
6. Apply State.Disabled via the lead's Core fixture separately to drone and engineer, during
   autonomous flight and direct flight; require server Hold, zero velocity and CMC MOVE_None
   within one pawn tick. Keep attempting local input/CMC moves and require no authoritative
   displacement. Follow/reposition must reject while disabled. Clear the temporary disable and
   issue a fresh reachable command; require Flying and recovery. Separately defeat each pawn
   through Core's GAS entry; require persistent defeat, no steering/movement and Core's documented
   handoff behavior (never repossess a defeated engineer). Record exactly-once defeat handling.
   Verify ASC actor-info refresh and Health/Energy/tag replication on owner and observer after
   enter/return. Client input does not require engineer CanAct; server movement and commands remain authoritative.

Write `runs/a20-m1/runtime.md` with tested SHA, tuning, each actual result, relevant logs/captures,
asset paths and operator sign-off separately. M1 is unaccepted until build, runtime, Core integration,
visual review and both-device operator tests pass. Baseline known pack errors belong in a separate
section; identify new errors rather than assuming they are baseline. End PIE, clean up only declared
fixtures, and follow editor-session handback for the three saved assets.

## Rerunnable native lead fixture

Prerequisites: successful combined Core+A20 build, reserved BP/Tuning/StateTree assets above,
L_Greybox PIE with Core controller and live engineer ASC, no already registered drone, clear
space 400 cm to engineer's +Y and at least 700 cm along +X. Do not run on a client or outside PIE.
This fixture spawns only its own transient drone and a transient invisible box blocker; no saves.
Use PIE's authority-world console; start a fresh PIE session if Core already has a drone.

```
Log LogAMEDrone Verbose
ame.DroneM1 follow
```

Follow runs for 60 seconds: walk, stop, turn and sprint while watching trajectory/mode. Telemetry
in Saved/Logs/CharacterLab.log records authority, mode, position, target, distance, speed and
stall-window elapsed time approximately 10 Hz (bounded by engine frame rate), plus swept capsule
hit events. Mode values are Hold=0, Follow=1, Reposition=2, Direct=3, Blocked=4. Missing/wrong
StateTree Drone context logs an Error before failing its task. No task tick means no autonomous
steering: verify actual mode/distance changes in this fixture, not just successful command return.

`ame.DroneM1 blocked` runs a 20-second deterministic default-tuning probe: spawns a query-blocking
box 150 cm ahead, commands +500 cm X, reports blocked-stop at 8 s, removes its own wall, explicitly
issues a new command, then reports recovery-arrival at 20 s. Require all three PASS markers and
telemetry proving the initial timeout bound and >=5 seconds stationary before explicit recovery.
The box is invisible; identify its probe actor in PIE or use collision display. Run in clear space;
other course obstacles can legitimately prevent the recovery-arrival check. Preserve failures.

`ame.DroneM1 direct` enters direct via Core and leaves 60 seconds for both-device flight/camera/
return checks. Its timeout destroys only its own drone, exercising Core loss recovery. END is
cleanup, not operator PASS. Stop PIE at any time to abort. The fixture's EndPlay destroys its owned
drone and box; Core handles return even when aborted while possessed. It never moves/destroys the
engineer. Each command refuses duplicate probes or an existing registered drone. Run cases one
at a time. Copy full logs to runs/a20-m1 with tested SHA/device/tuning/results; stop PIE afterward.

## Offline evidence

`tests/test_drone_flight.py` compiles/runs the production policy using c++ with compiler/runtime
diagnostics and 30/5-second timeouts. Lead deferred shared helper consolidation to a separate
post-M1 follow-up; sibling tests/Core are untouched. The existing single test now covers zero
range, follow offset/yaw, moving-target progress, stationary/oscillating blocked motion, all
active autonomy outcomes and range-before-tolerance ordering. No duplicate workflow test added.
Policy command positional booleans are removed; authority/ownership checks are explicit in the UE
adapter, where shared Core/CMC integration still requires engine evidence. Direct relevancy,
camera, owner restoration, fixture and shared GAS behavior are not proved by this standalone test.
Actual gates and private behaviour-changing mutation evidence are in the Niles report. No lead
build, editor, visual, network or operator result is claimed here. Blocked still requires an
explicit command to retry; F12 is awaiting operator ruling and has not changed.
