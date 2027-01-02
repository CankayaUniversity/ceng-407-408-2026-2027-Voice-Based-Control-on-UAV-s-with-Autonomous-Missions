# Phased Voice Intent Vocabulary, NLU Schema Scope, and GoalExpander Boundaries

## Context
Phase 1 introduced `MissionIntent` with nine single-UAV `VoiceCommandAction` values (`Arm`, `Disarm`, `Takeoff`, `Land`, `Hold`, `ReturnToLaunch`, `ChangeAltitude`, `ChangeHeading`, `Move`) and a top-level `int targetVehicleId = -1` field (`ADR-0005`, `ADR-0007`). As the voice pipeline expands into Phase 2 local NLU (`#76`: GLiNER2, Seq2Seq → UAV DSL, Tool-Use SLM + GBNF, and `GoalExpander`), Phase 3 Voice-to-Swarm (`#147`), and Object Tracking (Milestone #3), three schema and scope ambiguities emerged:
1. `ADR-0005` and early issues referenced a placeholder `StartSurveillance` action that does not exist in Wiki `Desteklenen Komutlar` (`Requirement,-Functionalities-and-System-Architecture.md`), whereas area scanning is defined as `ScanArea` (`REQ-CORE-046`–`REQ-CORE-048`).
2. Several documents listed `targetVehicleId` alongside `QVariantMap parameters` keys rather than as a top-level `MissionIntent` field.
3. Implementing Swarm and Object Tracking actions, DSL/GBNF schemas, and `GoalExpander` rules upfront inside Phase 2 (`#82`, `#85`, `#88`, `#95`) would bloat closed NLU grammars and couple Phase 2 single-UAV NLU delivery to unbuilt Swarm (`SwarmManager`) and Tracking (`REQ-CORE-056`–`REQ-CORE-065`) subsystems.

## Decision
1. **Unify `StartSurveillance` into `ScanArea`**:
   - Retire `StartSurveillance` across ADRs, schemas, and issues; area-scanning voice commands map exclusively to `ScanArea` (`REQ-CORE-046`–`REQ-CORE-048`).
2. **Strict `MissionIntent` Top-Level vs. Parameter Field Separation**:
   - Keep `MissionIntent::targetVehicleId` (`int`, default `-1`) strictly as a top-level field on `MissionIntent`, never duplicated inside `QVariantMap parameters`.
3. **Phase 2 Single-UAV Baseline (`#82`, `#85`, `#88`, `#95`)**:
   - **Atomic Actions** (1-to-1 pass-through in `GoalExpander`, never auto-expanded; invalid vehicle states fail `REQ-CORE-018` pre-condition checks): `Arm`, `Disarm`, `Takeoff`, `Land`, `Hold`, `ReturnToLaunch`, `ChangeAltitude`, `ChangeHeading`, `Move` (`distance` / `speed`), and `EmergencyStop`.
   - **Composite / High-Level Goals** (expanded deterministically in `GoalExpander` using `VehicleStateSnapshot`): `Orbit` and `GotoWaypoint` (Wiki: `Selected Waypoint`). When disarmed, `GoalExpander` prepends `[Arm, Takeoff(defaultAlt), <Goal>]`; when armed on the ground, `[Takeoff(defaultAlt), <Goal>]`; when airborne, `[<Goal>]`.
   - **Standardized Parameter Keys**: `altitude`, `distance` (travel distance for `Move`, orbit radius in meters for `Orbit`), `direction`, `speed`, `heading`, and `waypointNumber` (1-based mission plan waypoint index for `GotoWaypoint` and optional on `Orbit`, introduced with `#190`; plus top-level `targetVehicleId`).
   - **Zero Swarm / Tracking Coupling**: Phase 2 `GoalExpander` (`#85`) contains zero Swarm or Object Tracking logic and is structured as an extensible action-metadata / rule table for downstream phases.
4. **Priority Follow-Up — Map & Geofence Commands**:
   - Map-drawing / coordinate commands (`Geofence`, `AddWaypoint`, `AddRestrictedArea`) are excluded from the initial Phase 2 closed DSL/GBNF baseline and prioritized as the next single-UAV voice extension.
5. **Phase 3 Swarm Extension (`#147` / `#148`, `#188`)**:
   - Adds Swarm `VoiceCommandAction` entries (`SetFormation`, `SetSwarmMode`, `SplitSwarm`, `MergeSwarm`, `ScanArea`), `parameters` keys (`formation`, `swarmMode`, `targetArea`), NLU schema rules across GLiNER2 / UAV DSL / GBNF, and `GoalExpander` routing rules in `#188`.
   - Swarm commands route through `SwarmManager` (`VoiceExecutionContext`, `ADR-0010`, `ADR-0015`) without single-UAV `[Arm, Takeoff]` auto-expansion.
   - `ScanArea` delegates takeoff coordination to Swarm `Takeoff` mode (`T_sync`, `ADR-0012` / `REQ-CORE-100`) and `SwarmManager` rather than single-UAV `GoalExpander` expansion.
6. **Object Tracking Extension (Milestone #3, future Object Tracking voice task(s))**:
   - Adds Object Tracking `VoiceCommandAction` entries (`StartTracking`, `StopTracking`, `SetTargetClass`, `SetFollowDistance`, `SetFollowAltitude`), `parameters` keys (`targetClass`, `followDistance`, `followAltitude`), NLU schema extensions, and `GoalExpander` rules under future Object Tracking voice task(s) in Milestone #3.
   - `StopTracking`, `SetTargetClass`, `SetFollowDistance`, and `SetFollowAltitude` are strictly **Atomic** (1-to-1 pass-through).
   - `StartTracking` integrates into `GoalExpander` as a composite goal expanding `[Arm, Takeoff(defaultAlt), StartTracking]` when disarmed / grounded and `[StartTracking]` when airborne, gated by mandatory operator confirmation (`REQ-CORE-060`).

## Why
Scoping Phase 2 NLU schemas and `GoalExpander` strictly to single-UAV commands keeps the closed DSL and GBNF grammars concise, prevents premature coupling to unimplemented Swarm and Tracking subsystems, eliminates synonymous action ambiguity (`StartSurveillance` vs. `ScanArea`) and `targetVehicleId` schema drift, and defines clean extension seams for Phase 3 Swarm and Object Tracking integrations.
