# Core #16: M1 API contract

Status: A10 rebound at `2baca07` and A20 rebound at `87fda5d` confirm the original shared contract,
with the lead's cross-family review verifying their call sites. The `GetCommandRange()` override was also
observed read-only on A20 at `8a99d19`. Operator review rulings retain the native HUD for M1 playtesting and
keep the player in a live direct drone when the engineer is defeated.
The lead reports Core PR #17 merged as `9212b89` and built green. The route-failure HUD follow-up below
is based on that integration SHA and still needs its own review/build/runtime verification.
Follow-up base `9212b89`; original dispatch base `745d3fc`; branch `pkg/core/16-gas-foundation`.
Exploration only; GASP CMC and its hidden montage mannequin remain in place. Initial read-only seam inspection used A10 `ce9bb14` and A20 `2443aed`.

## GAS and damage (A10; also drone and passive enemy fixtures)

- Add exactly one `UAMEAbilitySystemComponent` (`Core/AMEAbilitySystemComponent.h`) to each gameplay pawn.
  It subclasses the replicated GAS ASC, owns `UAMEAttributeSet`, uses Full effect replication for M1,
  initializes owner/avatar to that pawn, and refreshes actor info on pawn controller changes on server/client.
  Native pawns implement `IAbilitySystemInterface::GetAbilitySystemComponent()` returning this component.
  The GASP Blueprint child cannot acquire a native base: callers use `UAMEAbilitySystemComponent::Find(Actor)`
  (explicit component lookup). UE 5.8 AbilitySystemGlobals also defaults LookForComponent=true;
  the explicit helper keeps the project call sites consistent.
  A10 continues passing the explicit ASC to its ability/montage/trace path. Avatar `ACharacter::GetMesh()` is
  the hidden mannequin, never Mechanic Girl's visual mesh. Grant configured `StartupAbilities` only on authority.
- `UAMEAttributeSet`: replicated `Health`, `MaxHealth`, `Energy`, `MaxEnergy`; GAS attribute getters;
  rep-notify uses GAS notification macros. `GetVitals()` may return null before initial client subobject
  replication; `CanAct()` fails closed until vitals exist. `IsDefeated()` does not infer defeat from missing
  vitals: it reports only a latched defeat, the defeat tag, or an available Health value at/below zero. The server creates the actor-owned attribute set
  and registers it with the ASC (UE requires an immediate actor Outer). Server initialization uses component defaults (100 each).
  Health/energy clamp to [0, max]; max is at least 1. Energy cost/cooldown abilities remain package-owned.
- `UAMEAbilitySystemComponent::CanAct()` rejects dead/disabled actors; `CanAttack(SourceASC)` is the
  static `UAMEGameplayLibrary` wrapper used by A10's adapter; it additionally rejects `State.Cover`.
- `UAMEGameplayLibrary::ApplyDamage(SourceASC, Hit, RawDamage, bHeavy, BlockChipFraction)` is a **trusted
  server-only function, not an RPC**. A10 calls it from its existing once-per-swing server-observed hit path.
  It rejects missing/non-Core ASCs, self/friendly hits (`TeamId`, engineer/drone 0, fixture enemy 1), defeated
  or disabled sources, defeated targets, and non-finite/non-positive damage or chip outside [0,1].
  Server-authored `RawDamage` and chip tuning are never sent by clients. A blocking target receives
  `RawDamage * BlockChipFraction` (operator-approved default 0.05, A10 may override from its server moveset).
  Native instant `UAMEDamageEffect` changes Health through GAS with a set-by-caller damage magnitude.
  Heavy/light classification is carried in the spec's dynamic asset tags; the hit is copied into effect context.
- A first authoritative Health transition to zero latches `State.Defeated`, cancels abilities and broadcasts
  `OnDefeated(AActor* Avatar)` exactly once per component lifetime. This is a server gameplay delegate;
  clients observe replicated attributes/tags, not a second defeat event. M1 has no resurrection/reset contract.
  `State.Disabled`, `State.Blocking`, `State.Cover` and `State.Defeated` are shared GAS tags.
  While `ame.Combat.NoDefeat` is on, as it is by default during combat tuning, Health clamps at 1 and no
  character is defeated.
  Melee contacts go through `UAMEMeleeComponent::Strike`, which resolves the guard and then calls
  `ApplyResolvedHit`; see [Shared melee core](melee-core.md). `ApplyDamage` remains the non-melee entry and
  honours a melee component's guard arc. Damage that passed through a block carries `State.Blocking` as a
  dynamic asset tag on its spec.
  `State.Combat.Opening.HeavyPunish` follows a light deflect; `State.Combat.Opening.LightPunish` follows a heavy deflect. Core registers
  those tags only; applying/consuming openings is deferred A10 work. Disrupt is deferred.

A10 adapter sequence: `CanAttack(Source)` → existing server trace/dedup →
`ApplyDamage(Source, Hit, Damage, bHeavy, server chip tuning)`. Core does not replace A10's swing gate.

Exact public declarations in `Core/AMEGameplayLibrary.h`:

```cpp
static bool CanAttack(UAbilitySystemComponent* SourceASC);
static bool ApplyDamage(UAbilitySystemComponent* SourceASC, const FHitResult& Hit,
    float RawDamage, bool bHeavy, float BlockChipFraction = 0.05f);
```

`CanAttack` is a read-only live/Core ASC and disabled/defeated check on either role; clients may use it
for UI/activation preflight, but the server rechecks it when applying damage. `ApplyDamage` returns false
for rejected input/authority/eligibility or a fully blocked zero-damage hit; true means the valid nonzero
instant GameplayEffect was applied. It is not a defeat return value. Neither function accepts RPC data.
`BlueprintAuthorityOnly` is advisory metadata; the implementation also enforces source and target authority.
The operator ruled 5% through neutral block (2026-11-30); the 0.05 default remains tunable.

Public AME dependencies: `GameplayAbilities`, `GameplayTags`, `GameplayTasks`, `CollisionsManager`,
`StateTreeModule`, `GameplayStateTreeModule`, `NavigationSystem`, plus `EnhancedInput` and `InputCore`
for the controller. `NavigationSystem` is public for **A20's ground-navmesh pathfinding**: complete-path queries
using the engineer as agent context, raised ground waypoints executed through CMC/StateTree, with partial/missing
paths rejected. A20 requested no additional AIModule dependency for this plan.
`CollisionsManager` must stay public for **A10's ACF blade trace component**, as well as Core's game-mode
collision master. It transitively brings ACF's `AscentGASRuntime` and `AscentTeams`; A10 disables ACF's
auto-damage and continues using Core/GAS as the damage authority.
`GameplayStateTree` is explicitly enabled in CharacterLab.uproject. No Mover plugin is disabled.

## Drone bridge and controller (A20)

`IAMEDroneControl` (`Core/AMEDroneControl.h`) is a native interface implemented by `ADroneCharacter`.
Its four original pure virtual functions match existing A20 signatures exactly:
`bool InitializeFlight(AController*, APawn*)`, `bool RequestFollow(AController*)`,
`bool RequestReposition(AController*, FVector)`, `void FlightInput(FVector)`.
A20 marks existing methods `virtual ... override`; no alternate flight implementation or Core dependency on Drone.
Review follow-up adds `float GetCommandRange() const`: A20 returns `Settings().CommandRange`, so Core does
not maintain a second range setting. This is a trusted C++ query, not an RPC; Core rejects non-finite/non-positive
range and projects the view-derived point inside that drone-centered sphere (1 cm inward for roundoff).
A20's existing RequestReposition remains the final server validator; the new getter does not bypass it.

Route-feedback follow-up: `virtual FText GetRouteFailureText() const = 0` exposes A20's current replicated
`RouteFailure` as local presentation text. A20 implements the override, returns empty text for `None`, and
owns reason replication/logging. A20 must clear `RouteFailure` to `None` on authority and replicate the clear
on successful route planning, entry to direct possession, unpossession, or a non-failure stop/cancel that abandons
the failed route; failure-induced stops must preserve their current reason. It removes its GEngine screen-message
ownership. This const query is not an RPC and changes no route state. `AAMEHUD` polls only its controller's
registered Drone through the native interface and displays nonempty text at the bottom left every frame, including when the radial is closed.
Clearing/changing the replicated reason clears/updates the display next frame; a missing/destroyed drone
or absent interface displays no message. Core owns rendering; there are no message IDs or expiry timers.
Add the shared ASC and native ability-system interface to the drone; Core owns no Drone source files.

`UAMEPlayerControlComponent` attaches to `/Game/AME/Core/BP_AMEPlayerController`, a child of `PC_Sandbox`,
so GASP's existing controller/camera/input behavior survives. This is the project controller's native layer.
The lead configures the A10 combat context, a Core direct-flight context, and a Core drone-command
context on that component. Command context stays present; flight context is added only during direct control.
Radial selection uses a non-consuming action; opening the menu balances controller look suppression until
release/cancel/cleanup, preserving pre-existing ignore-look state.
Core references A10-owned `/Game/AME/Engineer/Input/IA_EngineerLight`, `IA_EngineerHeavy` and
`IMC_EngineerCombat` (full paths in editor handback). `AAMEHUD` draws minimal greybox radial labels/highlight while the command is held. Core binds light/heavy actions to configured GAS ability classes, radial press/select/release to a small
Follow/Reposition/Direct menu (while direct: return), drone movement to `FlightInput`, and drone look locally.
It adds/removes only its own contexts; no GASP input asset is edited. Device mappings are lead-authored assets.

Trusted server setup: while possessing the engineer, call
`RegisterDrone(APawn* Drone)` on the controller component. It validates both shared live ASCs, calls
`InitializeFlight(Controller, Engineer)`, and remembers that exact pair. The drone must start within its
configured `CommandRange` of the engineer's yaw-relative follow point, or initialization/registration returns
false; see the fixture-placement prerequisite in `editor-handback.md`. No client can register arbitrary pawns.
Player command RPC payload is only `EAMEDroneCommand`; no actor, damage or destination supplied by clients.
Follow and reposition forward to A20's existing validated functions. Reposition derives a destination
from the server controller view (visibility trace), then clamps it to the drone-centered command range.
Direct control saves engineer crouch/movement state,
stops movement, requests crouch (holding in place even if it fails), adds `State.Cover`, then possesses drone.
Returning first possesses the saved engineer, restores its prior state, removes cover, then explicitly calls
`RequestFollow(Controller)`. Failed possession, external unpossession and drone destruction/defeat use the
same recovery path. Controller cleanup restores movement/crouch/cover/look state without re-possessing or
resuming autonomy. The authority Tick watchdog handles loss/external unpossession, alongside the synchronous
failed-possession check. Engineer is server-only controller state; only the Drone reference replicates to the owner.
If the engineer is defeated while the player directly controls a live drone, Core restores the engineer's
saved state/removes cover but keeps drone possession; Return cannot hand back to the defeated engineer.
A20 must permit responsible direct flight in that state, while still validating the drone's own health/authority.
Autonomous follow/reposition still requires a live engineer. Destroyed engineer, unavailable drone or external
unpossession retains the existing safe recovery behavior; no defeated/destroyed engineer is repossessed.
No defeat/respawn flow is added. The operator explicitly retained AAMEHUD/HUDClass for the M1 playtest.

`AAMEGameMode` hosts `UACMCollisionsMasterComponent`; lead creates `/Game/AME/Core/BP_AMEGameMode`
from it, selecting the project controller child and A10 engineer child. Only the lead changes greybox World
Settings; `DefaultLevel` and purchased/GASP assets remain the locomotion baseline.

## Acceptance and lead queue

The original contract has been confirmed through both package rebinds above; the getter override is present
on the observed A20 SHA. A20's direct-flight eligibility must incorporate the engineer-defeat ruling before
its affected runtime checks. Offline checks cannot prove
UHT/build, GAS replication, montage actor info, possession, crouch restoration, device input or locomotion.
Lead builds the reviewed Core and rebound packages using its scheduled build queue and
`scripts/editor.sh restart`, checks AME load and README locomotion, then runs authority/duplicate lethal hit/block chip/defeat tests and drone follow/reposition/direct/return,
failed handoff and drone-loss cases on server and owning client. Record observed results separately from
operator M1 playtests. See `editor-handback.md` for audited manual authoring steps and exact reservations.
