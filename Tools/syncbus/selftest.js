#!/usr/bin/env node
'use strict';
// Checks the codec round trip and that two participants see each other on the bus.
const assert = require('assert');
const { encode, decode } = require('./codec');
const { joinBus } = require('./bus');

const samples = [
  { type: 'Heartbeat', seq: 7, simTime: 12.5, source: 'generator', role: 'generator', wallMs: 1795300000000, entities: ['Car_01', 'Car_02'] },
  { type: 'EntityState', seq: 8, simTime: 12.5, source: 'generator', entityId: 'Car_01', entityType: 'GroundVehicle', entitySeq: 99,
    lat: 32.5541234567, lon: 35.0329876543, alt: 118.25, headingDeg: 87.5, pitchDeg: -1.25, rollDeg: 0.5, speedMps: 7.75, velEnu: [7.5, 0.25, 0], dr: 1, blocked: true, routeComplete: false, stale: false },
  { type: 'EntityRemove', seq: 9, simTime: 13, source: 'uut-1', entityId: 'UUT_01' },
  { type: 'ClockSync', seq: 10, simTime: 13, source: 'generator', state: 'Running', timeScale: 2, fixedStepHz: 60, epochWallMs: 1795299990000 },
  { type: 'Event', seq: 11, simTime: 13, source: 'generator', event: { type: 'RouteComplete', entityId: 'Car_02' } },
  { type: 'EntityInfo', seq: 13, simTime: 13, source: 'generator', entityId: 'Car_01', entityType: 'GroundVehicle', model: '/Game/Cars/SM_Car.SM_Car',
    bodyMin: [-2.25, -0.875, -0.5], bodyMax: [2.5, 0.875, 1.25] },
  { type: 'Command', seq: 12, simTime: 13, source: 'orchestrator', target: 'uut-1', command: { type: 'clock.play', id: 'o1', body: {} } },
];
for (const m of samples) {
  const buf = encode(m);
  const back = decode(buf);
  assert.ok(buf.length <= 1200);
  for (const [k, v] of Object.entries(m)) {
    if (typeof v === 'number' && !Number.isInteger(v)) assert.ok(Math.abs(back[k] - v) < 1e-5, `${m.type}.${k}`);
    else if (Array.isArray(v) && typeof v[0] === 'number') v.forEach((x, i) => assert.ok(Math.abs(back[k][i] - x) < 1e-5));
    else assert.deepEqual(back[k], v, `${m.type}.${k}`);
  }
  if (m.type === 'EntityState') console.log(`EntityState: ${buf.length} bytes`);
}
assert.equal(decode(Buffer.from('not a bus message at all')), null);
assert.throws(() => decode(encode(samples[1]).subarray(0, 40)));
console.log('codec: all round trips OK');

(async () => {
  const got = [];
  const a = await joinBus({ port: 17781, onMessage: (m) => got.push(['a', m]) });
  const b = await joinBus({ port: 17781, onMessage: (m) => got.push(['b', m]) });
  await a.send({ ...samples[1], source: 'A' });
  await b.send({ ...samples[0], source: 'B' });
  await new Promise((r) => setTimeout(r, 300));
  a.close(); b.close();
  assert.ok(got.some(([who, m]) => who === 'b' && m.source === 'A' && m.type === 'EntityState'), 'B hears A');
  assert.ok(got.some(([who, m]) => who === 'a' && m.source === 'B' && m.type === 'Heartbeat'), 'A hears B');
  console.log('multicast: two participants on one PC hear each other');
})().catch((err) => { console.error('FAILED:', err.message); process.exit(1); });
