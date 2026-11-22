# SimSpark Sync Bus — wire format v1 (step 4.1)

Companion to `Docs/ScenarioAPI.md` section 4. This is the byte-level definition shared by the
generator (C++, `UScenarioSyncSubsystem`), UUT simulators (same plugin) and tools
(`Tools/syncbus/*.js`).

## Transport

* UDP **multicast**, group `239.192.77.1`, port `7781` (configurable), TTL 1, multicast loopback
  on (several programs on one PC see each other). Every participant binds the port with
  address reuse and joins the group.
* One datagram = one message, at most 1200 bytes. No fragmentation, no acknowledgement:
  loss is covered by Dead Reckoning and periodic re-sends.
* All numbers **little-endian**. Floats IEEE-754. Strings: `u8 length` + UTF-8 bytes (max 255).
  Long strings (JSON): `u16 length` + UTF-8.

## Header (every message, 20 bytes + participant id)

| offset | type | field |
|---|---|---|
| 0 | u32 | magic `0x31425353` (bytes `S S B 1`) |
| 4 | u8 | version = 1 |
| 5 | u8 | message type |
| 6 | u16 | flags (0, reserved) |
| 8 | u32 | sequence number, per sender, +1 per message |
| 12 | f64 | sender's simulation time (s) |
| 20 | str8 | sender participant id (e.g. `generator`, `uut-ugv1`) |

Receivers drop: wrong magic or version, their own participant id, and truncated messages.
Unknown types are ignored (forward compatible).

## Message types

### 1 Heartbeat (1 Hz)

| type | field |
|---|---|
| str8 | role (`generator`, `uut`, `orchestrator`, `recorder`) |
| f64 | sender wall clock, Unix ms |
| u16 | number of owned entities N |
| N × str8 | owned entity ids |

A participant not heard for 5 s is stale; its entities go stale with it.

### 2 EntityState

| type | field | unit |
|---|---|---|
| str8 | entity id | |
| str8 | entity type | e.g. `GroundVehicle` |
| u32 | entity sequence number | +1 per state of this entity |
| f64 | latitude | deg WGS-84 |
| f64 | longitude | deg |
| f64 | altitude | m (datum of the scenario georeference) |
| f32 | heading | deg, compass |
| f32 | pitch | deg, nose up + |
| f32 | roll | deg, right side down + |
| f32 | speed | m/s |
| f32 × 3 | velocity E, N, U | m/s |
| u8 | dead-reckoning model: 0 static, 1 FVW (constant velocity, world) | |
| u8 | flags: bit0 blocked, bit1 route complete, bit2 stale-at-source | |

Only the entity's **owner** sends it. Sending rule (owner side):
1. the owner runs the same DR model on what it last sent and sends when the true position is
   more than **0.3 m** from the prediction or the heading differs by more than **2°**;
2. or **1 s** has passed (heartbeat for a still entity);
3. or the entity starts / stops moving;
4. **proximity mode**: while a foreign entity is within **25 m**, every step (≤ 60 Hz).

Receivers keep the newest by entity sequence number, extrapolate with the DR model to their own
"now" (`simTime` + time since reception), mark it stale after 5 s and drop it after 10 s.

### 3 EntityRemove

| str8 | entity id |
|---|---|

### 4 ClockSync (master only, 10 Hz and on every change)

| type | field |
|---|---|
| u8 | state: 0 Stopped, 1 Running, 2 Paused |
| f32 | time scale |
| f32 | fixed step rate (Hz) |
| f64 | epoch wall ms: wall time (Unix ms) at which simTime would have been 0 at this rate |

### 5 Event

| u16-str | event JSON (`Docs/ScenarioAPI.md` 2.3) |
|---|---|

### 6 Command

| type | field |
|---|---|
| str8 | target participant id |
| u16-str | command JSON (`{ "type": "route.set", "id": "...", "body": { ... } }`) |

### 7 EntityInfo (owner, every 2 s per entity) — step 4.2

| type | field | unit |
|---|---|---|
| str8 | entity id | |
| str8 | entity type | |
| str8 | model hint | asset path (`/Game/...`) or name; may be empty |
| f32 × 3 | body box min: forward, right, up | m, travel frame, relative to the reported position |
| f32 × 3 | body box max: forward, right, up | m |

The box is what the other participants collide with. Until it arrives, receivers use a default
for the entity type (car 4.5 × 1.9 × 1.5 m, person 0.6 × 0.6 × 1.8 m, drone 1 × 1 × 0.4 m).

## Ghosts (step 4.2)

Every receiver keeps a local stand-in (ghost) for each foreign entity:

* **Collision** — a box of the body size that blocks queries on every channel. The obstacle
  sweep of the local entities sees it, so a generator vehicle stops `StopMarginM` (1 m) in front
  of a UUT and reports `Blocked` with `by: "UUT_01 @ uut-test"`. Ghosts never feed the NavMesh
  and are never ground to stand on.
* **Pose** — the dead-reckoned position, every frame. When a new state makes the prediction
  jump, only the visual blends in (0.15 s); the collision box is always at the best estimate.
  Ground entities whose altitude is off the local terrain by more than 1 m are put on it.
* **Visual** — a mesh fitted into the box: a configured mesh per entity type, else the sender's
  model hint if this project has that asset, else a translucent purple box. Grey when stale.
  A label shows `entity (owner)`.
* Removed with the entity (EntityRemove, or 10 s of silence).

Unreal settings (`[/Script/ScenarioCore.ScenarioSync]`):

```ini
Ghosts=True                ; -SyncNoGhosts on the command line turns them off
UseSenderModels=True
SnapGhostsToGround=True
+GhostMesh=GroundVehicle,/Game/Vehicles/SM_Jeep.SM_Jeep,0   ; type, mesh, yaw (deg) to turn the mesh forward to +X
```

Limits: the sweep looks along the direction of travel, so a foreign entity hitting a stopped
local vehicle from the side or behind is that simulator's job (its own sensors see the
generator's vehicles through its ghosts — step 4.3).

## Sizes and rates

EntityState is about 130 bytes. 20 vehicles at 60 Hz in proximity mode: 156 kB/s — negligible
on a LAN. Outside proximity, DR sends far less (a vehicle at constant speed on a straight line:
1 Hz).

## Configuration (Unreal, `[/Script/ScenarioCore.ScenarioSync]` in DefaultGame.ini)

```ini
Enabled=True
ParticipantId=        ; empty: generator-<computer>-<process id>
Group=239.192.77.1
Port=7781
```

Command line: `-SyncId=`, `-SyncGroup=`, `-SyncPort=`, `-SyncOff`.
