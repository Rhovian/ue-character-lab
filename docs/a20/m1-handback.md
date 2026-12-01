# A20 #13 — M1 source handback

Base: `745d3fcc12a490afb2a3c7e79a01248951a3e243`, branch `pkg/a20/13-drone`.
Owner: A20, `Source/AME/Drone`, its offline test and the proposed assets below.
M2–M4 are not implemented. No binary assets changed. M1 acceptance remains pending.

## Operator rulings and Core dependency

F12 ruling: “#3 yes” to ground navmesh pathfinding. Autonomous follow/reposition now use
walkable routes on the engineer's navmesh at a tuned height above ground. Targets with no
complete route hold and report; one-shot requests stop, while continuous Follow retries. This supersedes the former straight-line/human-only recovery
proposal; no wandering, teleport or custom path search is used. Direct flight stays free CMC flight.

Final N2/N12 rulings: new Direct entry is refused after engineer defeat; an already controlled,
live drone stays controlled when the engineer goes down. Continuous Follow waits/retries on its
own for an off-mesh follow point. One-shot Reposition stops/reports. Elevated openings are accepted
as manual-flight-only for M1; autonomous openings must be engineer-ground-walkable.

Second ruling: while already directly controlling a live drone, engineer defeat keeps the player
in that drone. Core clears cover and rejects hand-back. A20's direct eligibility requires only the
drone's CanAct; autonomous flight and initial setup still require both live ASCs. Drone defeat or
disablement stops movement. No revival, respawn or HUD change is introduced.

Core foundation PR #17 is merged at integration 9212b89 (lead-reported green Core build).
A20 additionally requires follow-up Core PR #18's pure virtual GetRouteFailureText contract
(relayed at 0268103). Core supplies NavigationSystem (no additional AIModule), GAS/StateTree
modules, GameplayStateTree enablement, GetCommandRange and engineer-defeat retention. A20 implements
IAMEDroneControl and IAbilitySystemInterface with one UAMEAbilitySystemComponent. Core owns
ASC actor-info/attributes/grants/replication, controller/input, possession/return and cover.
GetCommandRange returns Settings().CommandRange; Core clamps its server-view candidate inside
that drone-centered sphere. Drone Core includes are source-relative (../Core), matching this module's current lack of root
include paths/Public-Private layout; Build.cs is unchanged. No Core commit is merged into this package branch; the Core-only build is not A20 build evidence.

Server setup: spawn the reserved child, then UAMEPlayerControlComponent::RegisterDrone while
engineer is possessed. Both ASCs must be initialized/live. Initial Follow may register in FollowWaiting if its current
point is off-mesh; it will acquire a route on its own when one becomes available. Do not call InitializeFlight before RegisterDrone: setup is one-shot. Rejected initial intent
rolls back responsible/engineer/owner assignment; a temporarily missing route does not reject Follow intent. Find explicitly discovers the BP engineer ASC.
Human/StateTree callers use the same server RequestFollow/RequestReposition methods and
responsible controller; no client actor/destination/authoritative values are trusted. Unauthorized,
nonfinite, out-of-range or direct-mode commands reject. An authorized unrouteable Reposition returns false, stops in Blocked and reports the reason.
RequestFollow true acknowledges a validated continuous intent, not an immediately available path:
it may enter FollowWaiting, with visible reason, then acquire a route automatically. A follow intent
replaces an older route, but accepted route destinations still publish only after path validation.

Core owns local input contexts (no IMC_Sandbox edit), normal-time radial routing, cover/hide and
return. Local FlightInput takes a finite clamped world vector under local player possession;
it does not require engineer relevance, ASC replication readiness or replicated-mode arrival.
CMC handles prediction/server correction. Server direct input/eligibility remain authoritative.
Any possession suspends autonomy; authorized possession enters Direct, and unpossession holds
and restores net owner. A living engineer return explicitly issues RequestFollow after possession.

Proposed controls: WASD/mouse, Space/Ctrl altitude, Tab enter/return; gamepad left stick flight,
right stick look, shoulders altitude, View enter/return. Lead assets may tune these. Stop+crouch
in place is the first cover posture; failed crouch holds. Core restores acquired state on normal
return/failure; it owns the special engineer-defeat path. Bindings and camera feel need operator tests.

## Navigation and tuning

CMC Flying, radius/half-height 25 cm, speed 500 cm/s, acceleration 800 cm/s², braking 1000 cm/s².
FollowOffset defaults to (-250,100,0) cm; its yaw-relative XY point is projected to the ground navmesh.
GroundHeight=150 cm supplies autonomous altitude. Intermediate corners carry configured speed; the ground-height entry leg and final waypoint brake for capture/arrival.
Reposition Z is a projection hint, not a request
for arbitrary autonomous altitude. NavigationDestination replicates the projected endpoint + height;
CommandDestination is the requested follow/reposition point. Arrival is within Tolerance=35 cm of
the raised endpoint. WaypointTolerance=10 cm supplies close-capture fallback and the height-sample lookahead minimum;
it is not an enlarged corner-cutting radius. Intermediate corners also advance after passage beyond
the incoming segment's endpoint plane (XY for ground corners), independent of sample speed or
missing the small sphere. First-entry passage uses full 3D so XY overshoot cannot skip altitude
settling. Zero-length duplicate corners skip; the final point is never consumed by capture/passage.
A local shared path owns the native point array throughout each cursor iteration.

ProjectionExtent=(75,75,500) cm bounds goal projection and horizontal start snapping. Start-only
vertical depth is max(ProjectionExtent.Z, CommandRange + GroundHeight), so an otherwise in-range
return from 8 m altitude can descend collision-safely onto its first raised ground waypoint.
Goal projection stays bounded independently: unreachable elevated goals do not become accepted.
A roof/air obstruction may prevent descent and must report FlightObstructed rather than teleport. Complete
native paths only: missing navdata, failed projections, partial/unreachable paths and off-mesh links
fail visibly. No jump/link traversal. Engine nav invalidation stops/reports rather than steering stale
points. Follow replans when its requested point moves >=50 cm, at most once every 0.25 s; it preserves
the stall window so moving-target requests cannot hide physical obstruction. Endpoints/waypoints
stay on the ground path. A small forward nav-surface sample adjusts height between corners on slopes.
A failed optional surface sample keeps the raised corner Z instead of terminating the route;
required start/goal projection fails that route query (Follow retries; Reposition stops). Near corners/arrival, the raised corner Z is
retained for precise completion. Validate trunk/perimeter overshoot and height on ramps.

Native pathfinding handles routes around obstacles. If the raised flight corridor itself is physically
blocked despite ground reachability, <10 cm signed motion toward the prior segment over 2 s stops
and reports FlightObstructed. Target motion does not consume that window. Follow failure holds still in FollowWaiting and re-queries at FollowRepathSeconds (at least 0.1 s),
even if the engineer has not moved. Each attempt uses the current follow point; repeated unchanged
failures do not spam logs. On success it clears the reason, resets the held progress window and
resumes Follow without a human command. Replanning a moving active route still preserves its
stall window. This bounded retry applies to failed/invalidation/obstructed follow routes too, and
never steers stale points. Reposition stays Blocked until a fresh command. Existing raw command
range rejection remains; an active Follow that exceeds CommandRange=3000 cm waits until valid.
No full co-op proof, arbitrary 3D navigation, air avoidance or automatic teleport is claimed.

Direct-entry eligibility now takes explicit intended control and cannot read a mode that
PossessedBy just overwrote. Entry explicitly uses FlightControl::DirectEntry and requires a live pair; retention in an
already controlled drone uses Direct and needs only the drone ASC. Core must reject Direct when
PairAlive is false before cover/movement mutation or Possess, and recheck before Possess. The
read-only Core BeginDirect implementation already does both: no additional Core API/edit needed.

RouteFailure is replicated and BlueprintReadOnly: None, NoNavigation, Unreachable, RouteInvalidated,
FlightObstructed, OutOfRange. Failure zeroes velocity/pending input and logs to LogAMEDrone. GetRouteFailureText returns current
text (empty when none); Core AAMEHUD renders it through the shared interface. No A20 GEngine
message, recyclable object ID or manual OnRep call remains. A20 clears RouteFailure on every
StopFlight (including possession/unpossession) and on accepted planning. FailRoute stops first,
then sets its fresh reason. Thus old route errors do not persist into Direct or a new context.
CommandDestination/NavigationDestination publish only a validated plan; rejection preserves the
previous accepted destinations, while RouteFailure independently communicates why it stopped.
Wrong-owner/range malformed requests reject
without replanning. Camera uses absolute/pawn-control rotation and a collision-probed 250 cm spring
arm with 100 cm socket height; body rotation cannot orbit the camera position.

## Lead queue and reservations

A20-M1-build: reviewed combined Core+A20 source, NavigationSystem, dedicated editor checkout and
exclusive slot. Lead alone runs full scripts/editor.sh restart (no hot reload), checks AME/logs and
README DefaultLevel CMC/Mechanic Girl locomotion/traversal smoke. Stop on failure; record tested SHA.

A20-M1-runtime prerequisites: lead builds L_Greybox navigation for the engineer agent, covering the
drone course, with connected routes around trunks and a clearly disconnected target island for the
negative case. Record navdata/agent settings and build result. Level/nav actors are lead-owned;
A20 does not reserve/edit them or rerun the whole greybox generator. Old non-nav fixtures cannot
satisfy this new ruling. Missing navmesh must fail visibly rather than fall back to straight-line flight.

Exact requested A20 binary reservations (lead confirms A21 separation and LFS backup before saves):

- Content/AME/Drone/BP_ProjectDrone.uasset
- Content/AME/Drone/Data/DA_DroneTuning.uasset
- Content/AME/Drone/ST_DroneFlight.uasset

No worker .umap/external-actor edits. Core input/fixture assets and nav level edits need their own lead
reservations. Lead follows editor-session handback on the frozen package SHA; binaries stay in LFS.
No Python editor script is supplied. Native fixture APIs use compiled C++ and await the lead build.
All probe implementation/command code is under !UE_BUILD_SHIPPING, with no reflected test class.
TimerManager and weak shared-pointer delegates own tick scheduling; world cleanup aborts the probe.
Manual asset guidance uses prior read-only StateTree header/stub audit at
/Users/tp/code/ue-character-lab/Intermediate/PythonStub/unreal.py:634982. Any automated replacement
needs its own post-build API/property/instance-editability audit before execution.

One-time manual asset setup:

1. Create UDroneTuning data asset with the new Navigation fields/defaults. Set Tuning on the child
   BP class defaults (EditDefaultsOnly), not its placed instance. Do not add another ASC to the BP.
2. Inherited mesh: /Game/AdvancedCompanionDroneSystem/Mesh/Drone/Legacy/SKM_LegacyDrone with pack
   materials. Gun: pack SM_LegacySkillGun, visually align and record socket/transform. No coupled
   ABP_LegacyDrone; static hover is the initial visual review proposal. Animation glue remains editor
   work if required by operator. Pack assets unchanged; visual swaps do not alter flight logic.
3. StateTreeComponentSchema actor context ADroneCharacter, one persistent AME Drone Flight task,
   Drone bound to actor context. Assign via Autonomy SetStateTree in BP Construction Script while
   logic is not running. Auto start off; native BeginPlay starts authority only. Compile/save the
   three reserved assets. Missing context logs Error and fails; verify actual server task ticks.

## Rerunnable native fixture

L_Greybox PIE authority console only; Core controller/HUD, live engineer, no registered drone,
reserved assets and built engineer navmesh. Use a clear single-floor zone: 400 cm to engineer's +Y
and a straight +X lane. The probe chooses travel max(500,4*Tolerance), capped at CommandRange/4;
it rejects a range too small for the tuned arrival tolerance and air blocker. No elevated nav
surface may lie within the invalid-goal projection area. Use the separate corners setup below for the detour probe. Keep tuning fixed during one run;
retune between runs. It reads current Tolerance and derives automated timing from BlockedSeconds,
speed, acceleration and braking. START logs check/deadline; configurations needing >300 s reject.
Follow/direct keep a separate 60 s operator observation window, not a gameplay tuning copy.

```
Log LogAMEDrone Verbose
ame.DroneM1 follow
```

Follow: walk, turn, stop and sprint. Shared category samples mode/location/accepted target/distance/
speed/stall at approximately 10 Hz (frame-rate bounded), hits, route failures and task errors.
Modes: Hold=0 Follow=1 Reposition=2 Direct=3 Blocked=4 FollowWaiting=5. Inspect NavigationDestination/RouteFailure
on authority/observers and Core HUD text. START/END is not evidence of successful steering.

`ame.DroneM1 unreachable`: requests a within-range target raised beyond tuned goal projection;
if tuning cannot fit that target in CommandRange it refuses with an error. Require
unreachable-rejection PASS, Core HUD failure text and rejection-remains-stopped PASS at the
printed check time. That second marker verifies persistent rejected state, not a physical-stall
bound. It then issues a reachable command and requires explicit-recovery-command PASS (including
empty failure text) and recovery-arrival PASS within the printed deadline/tuned Tolerance.

`ame.DroneM1 obstructed`: requests a reachable straight lane, then creates its own air-only box,
marked unable to affect navigation, midway at the raised endpoint height. Ground path stays valid.
Require flight-obstruction-bound PASS with FlightObstructed/zero velocity by the printed check
time. Inspect hit/telemetry timestamps to prove BlockedSeconds from actual collision stop.
The invisible blocker uses ECR_Block and also blocks the engineer (default width 10 m), until
its printed check time or abort cleanup. Keep the engineer out of the probe lane while it runs.
The probe then removes only its blocker, issues a fresh command and requires cleared failure/text
and recovery-arrival PASS. This specifically exercises stall-to-FlightObstructed wiring. It is not
a nav-detour test; use manual course cases below for that guarantee. Preserve all failed results.

`ame.DroneM1 corners`: targeted R1 check on an actual detour. With default tuning, lead places the
normally grounded engineer at XY=(3300,-400) in PIE, so the probe starts near (3300,0) and commands
+500 X across the d40 trunk at (3500,0). Build nav for this course first. Keep the engineer stationary
and don't save the PIE setup. Other tuning uses the printed/chosen travel, so position the lane to
cross a known trunk accordingly. It refuses paths with fewer than three points; require
corner-route-nontrivial PASS and corner-route-arrival PASS by the printed deadline. Point count
alone is not proof of turn geometry: retain the actual route/corner positions and verify the path
turns around the trunk. `corner-pass` logs include index, location, corner and distance; require
ascending intermediate indices (>=1), especially a passed point outside WaypointTolerance, then
final Hold within Tolerance. No persistent orbit, rising stalled timer without hits or false
FlightObstructed in an otherwise clear route. Repeat the d40/spacing200 band and then d60/d80.
This probe creates no obstacle or saved actor beyond its transient drone. No local run is claimed.

`ame.DroneM1 direct`: enters through Core for device/camera/return checks. Timeout destroys its
drone, exercising Core loss handling. No hand-back to a defeated engineer is allowed by the current
retention ruling. END means cleanup, not operator PASS. Stop PIE to abort: the world-cleanup hook
clears the timer/delegates and destroys only the probe's transient drone/blocker. No reflected fixture
actor or saved level mutation. Duplicate probes/registered drones refuse. Run cases one at a time.

## Runtime acceptance (lead and operator, still pending)

60-second bound per manual case; preserve logs on failure and stop PIE between groups.

1. Run the targeted corners probe above first. Corner passage must not skip a before-plane point
   or complete the final waypoint, and the 10 cm capture/lookahead tuning must stay small. Ground-
   height entry must settle before ordinary corner carry speed. Then follow/reposition around existing d40/60/80 cm trunks at 200/350/500 cm spacing and around a
   ground obstacle whose direct line is blocked but nav route is connected. Require observable
   detour waypoints, no straight-line cutoff through the obstacle, reachable arrival within 35 cm
   of NavigationDestination, Follow retaining its mode and Reposition entering Hold. Judge spacing,
   acceleration/braking. Verify GroundHeight against the nav surface on flats, slopes and corners.
2. Missing navdata, disconnected island/partial path, failed required start/goal projection and invalidated route:
   query failure/held movement as applicable, zero velocity, visible reason on authority/observer and
   persistent replicated reason for late observers through the Core HUD getter. For Follow require
   FollowWaiting and automatic retry/recovery; for Reposition require terminal Blocked. No wandering. A fresh reachable command recovers.
   A failed optional 1 cm height sample near trunk erosion/perimeters must retain corner Z and
   keep following the valid path. A flight-only overhead blocker with ground path valid must stop/report within 2 s without progress
   plus one StateTree tick. Use Reposition for 5 s terminal-stop evidence; Follow holds and retries. Check wrong-controller/nonfinite/range
   rejects separately and repeated command feedback. No stale path or off-mesh-link flight.
3. Stand the engineer with the yaw-relative follow point inside a thick wall/off-mesh area. Require
   FollowWaiting, zero velocity, visible waiting reason, and repeated queries no faster than the tuned
   interval. Move/turn so that point becomes reachable: Follow resumes without another command and
   clears failure text. Also restore nav availability with the engineer stationary: retry must not
   depend on FollowRepathDistance. While waiting, Direct/reposition/return or defeat must cancel or
   replace the retry intent; no autonomous input can survive Direct possession. Confirm an identical
   one-shot reposition failure remains Blocked with no retry. Then follow a moving/turning engineer
   through a detour, including repeated replans; progress cannot be
   mistaken for a stall or repeatedly reset to conceal blockage. Both command callers and StateTree
   use the same server methods. Missing bindings must produce the recorded task error.
4. Return from at least 8 m altitude while still within CommandRange: safe descent, normal engineer
   control and automatic Follow restored. If a real ceiling blocks descent, stop/report that physical
   obstruction. Keyboard/mouse and gamepad direct fly/look/altitude/return, openings and camera probe,
   body turns/strafe, engineer crouch/hold fallback/restoration and movement/traversal after normal
   return. Possession failure, external unpossession and drone destruction/defeat use Core recovery.
   Before Direct, force a route failure, enter/return and verify Core HUD failure text clears on
   possession, unpossession, successful route and ordinary holds. Inspect rejected goal publication:
   accepted destinations stay unchanged. Check sustained intermediate-corner speed, final braking,
   and progress-window recovery from a backward shove. Autonomous openings/overhangs must be
   engineer-ground-walkable; elevated openings are direct-only under the current navmesh ruling.
5. With the engineer already defeated, submit Direct: Core must reject before cover/Possess and
   the drone must not enter Direct. Separately, while directly controlling a live drone, defeat
   engineer via shared GAS: keep direct possession,
   move/turn/ascend, cover cleared by Core, Return rejected and defeated engineer never repossessed.
   Drone defeat/disable still stops authoritative movement. In autonomous modes, engineer defeat/
   disable still stops flight. Clearing a temporary disable plus new valid command restores Flying.
6. Listen server, owning client, observer and late observer: persistent mode/navigation endpoint/
   failure state, authoritative movement and ASC owner/avatar/controller/Health/Energy/tags. Fly
   >15000 cm from engineer to close its client channel, keep moving and test permitted return;
   repeat under delayed handoff replication. Client cannot forge authoritative state. Full co-op deferred.
7. Legacy body/gun/material review and visual swappability; operator explicitly signs off M1 tuning,
   controls, ground-nav restriction and camera feel. No merge/screenshot substitutes for these results.

Preserve build output, Saved/Logs/CharacterLab.log, server/client logs, approximately 10 Hz trajectories,
property/nav exports and captures under runs/a20-m1. runtime.md records actual tested integration SHA,
nav/tuning assets, each case/result and operator sign-off separately. Known purchased-pack baseline
errors belong in a separate section. Stop PIE and clean only declared fixtures before session handback.

## Offline evidence

The existing single tests/test_drone_flight.py test compiles the production policy with c++ and 30/5 s
timeouts/diagnostics. It covers range/zero, yaw offset, moving-target progress, arrival/stall boundaries,
raised route points, intermediate/final cursor retention, direct/autonomous ASC eligibility,
failed route-query vs degraded height-sample classification, deep start return, corner carry speed and
bounded backward progress, explicit DirectEntry vs retained Direct, continuous Follow retry
versus one-shot stop, interval minimums even for nonpositive runtime tuning, sparse two-turn corner
passage, final-point retention and full start-projection envelope. Existing cases were extended rather than duplicated. Removed
obsolete raw follow-vs-reposition target-selection scaffolding now replaced by nav waypoints. No second
harness/workflow test added; shared helper consolidation remains a separate lead-approved follow-up.
The offline gate does not execute NavigationSystem, UHT, CMC, GAS replication or the native PIE fixture.
Actual gate output/mutation evidence is in the Niles report. No UE/runtime/operator pass is claimed.
