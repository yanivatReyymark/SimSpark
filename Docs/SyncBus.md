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
