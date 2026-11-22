# Sync bus tools (Node.js 22+, no packages)

Wire format: `Docs/SyncBus.md`. Default group 239.192.77.1, port 7781.

| tool | what |
|---|---|
| `node Tools/syncbus/monitor.js [--raw]` | participants, entities, rates; `--raw` prints every message |
| `node Tools/syncbus/sim-participant.js [--free]` | fake UUT simulator: `UUT_01` driving a 30 m circle near the walled pit, Dead Reckoning send rules; follows the generator's clock (`--free`: always moves) |
| `node Tools/syncbus/selftest.js` | codec round trips + two participants on one PC |

Options of the fake participant: `--id`, `--entity`, `--center-e`, `--center-n` (metres from the
scenario origin), `--radius`, `--speed`.
