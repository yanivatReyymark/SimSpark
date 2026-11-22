# Sync bus tools (Node.js 22+, no packages)

Wire format: `Docs/SyncBus.md`. Default group 239.192.77.1, port 7781.

| tool | what |
|---|---|
| `node Tools/syncbus/monitor.js [--raw]` | participants, entities, rates; `--raw` prints every message |
| `node Tools/syncbus/sim-participant.js [--free]` | fake UUT simulator: `UUT_01` driving a 30 m circle near the walled pit, Dead Reckoning send rules; follows the generator's clock (`--free`: always moves) |
| `node Tools/syncbus/selftest.js` | codec round trips + two participants on one PC |

Options of the fake participant: `--id`, `--entity`, `--center-e`, `--center-n` (metres from the
scenario origin), `--radius`, `--speed`.

## Step 4.2 test: a generator vehicle stops for a UUT ghost

```
node Tools/syncbus/sim-participant.js --block Car_01 --ahead 20
```

Start it before pressing Play in Unreal (Car_01 stands at its start pose). It waits until it
hears Car_01, then parks `UUT_01` across Car_01's heading 20 m in front of it and publishes its
body box (4.6 × 2.0 × 1.6 m). In Unreal a purple box labelled `UUT_01 (uut-test)` appears there.
Press Play: Car_01 drives toward it and stops about 1 m short; the panel and the API show
`Blocked by UUT_01 @ uut-test`. Stop the script (Ctrl+C): the ghost disappears and Car_01
continues.

The script also prints, once a second, the gap between its body and the nearest foreign body
(`nearest generator-.../Car_01: 1.05 m`), or `CONTACT` if they overlap — the view from the UUT side.

From Unreal: the panel row **UUT test** runs the same script as participant `uut-panel` — *Circle*,
or *Block selected* (parks across the selected entity's route, 20 m ahead along the path it will
drive, `--at-geo`) — and *Stop* (sends `q`: the script removes
its entity from the bus and exits). The status shows the script's last line, e.g.
`nearest .../Car_01: 1.05 m`, red on CONTACT. Like the web gateway, it keeps running after Play
stops. Typing `q` + Enter in a console window does the same as Stop.

Other modes: `--at E,N [--heading deg]` parks at a point; default is the circle.

If two processes publish with the same `--id`, the ghost jumps between their positions; the script
prints `WARNING: another process publishes as ...`.
