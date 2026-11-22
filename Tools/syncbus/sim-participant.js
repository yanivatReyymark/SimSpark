#!/usr/bin/env node
'use strict';
// A fake UUT simulator on the sync bus, for testing the generator without a real UUT:
// one vehicle driving a circle, published with the Dead Reckoning rules of Docs/SyncBus.md.
// It follows the master clock (moves only while ClockSync says Running); --free ignores it.
//   node Tools/syncbus/sim-participant.js [--id uut-test] [--entity UUT_01]
//        [--center-e -20 --center-n -80] [--radius 30] [--speed 8] [--free]
const { joinBus } = require('./bus');
const { frame } = require('./geo');

const arg = (name, def) => { const i = process.argv.indexOf('--' + name); return i > 0 ? process.argv[i + 1] : def; };
const id = arg('id', 'uut-test');
const entityId = arg('entity', 'UUT_01');
const center = { e: +arg('center-e', -20), n: +arg('center-n', -80) };
const radius = +arg('radius', 30);
const speed = +arg('speed', 8);
const free = process.argv.includes('--free');
const geo = frame();

let seq = 0, entitySeq = 0, simTime = 0, angle = 0, running = free, lastClock = 0;
let sent = null; // last sent state, for dead reckoning
const foreign = new Map();

function state() {
  const e = center.e + radius * Math.cos(angle), n = center.n + radius * Math.sin(angle);
  const moving = running && speed > 0;
  const dir = angle + Math.PI / 2; // counter-clockwise tangent
  const ve = moving ? speed * Math.cos(dir) : 0, vn = moving ? speed * Math.sin(dir) : 0;
  const heading = ((90 - (dir * 180) / Math.PI) % 360 + 360) % 360;
  return { e, n, ve, vn, heading, speed: moving ? speed : 0 };
}

joinBus({
  onMessage: (msg) => {
    if (msg.source === id) return;
    if (msg.type === 'ClockSync' && !free) { running = msg.state === 'Running'; lastClock = Date.now(); simTime = msg.simTime; }
    if (msg.type === 'EntityState') foreign.set(`${msg.source}/${msg.entityId}`, { at: Date.now(), ...geo.toEN(msg.lat, msg.lon) });
  },
}).then((bus) => {
  console.log(`${id}: publishing ${entityId} (circle r=${radius} m around E${center.e} N${center.n}, ${speed} m/s)${free ? ' free-running' : ', follows the master clock'}`);
  const dt = 1 / 60;
  let lastBeat = 0, sentCount = 0, lastReport = Date.now();
  setInterval(() => {
    if (!free && Date.now() - lastClock > 3000) running = false; // no master: hold still
    if (running) { angle += (speed / radius) * dt; simTime += dt; }
    const s = state();
    const now = Date.now();

    // dead reckoning check against what we last sent
    let send = !sent || now - sent.at >= 1000 || (sent.speed > 0) !== (s.speed > 0);
    if (!send) {
      const t = (now - sent.at) / 1000;
      const pe = sent.e + sent.ve * t, pn = sent.n + sent.vn * t;
      const dh = Math.abs(((s.heading - sent.heading + 540) % 360) - 180);
      send = Math.hypot(s.e - pe, s.n - pn) > 0.3 || dh > 2;
    }
    // proximity mode: anything foreign within 25 m -> every step
    if (!send) for (const f of foreign.values()) if (now - f.at < 5000 && Math.hypot(f.e - s.e, f.n - s.n) < 25) { send = true; break; }

    if (send) {
      const ll = geo.toLatLon(s.e, s.n);
      bus.send({ type: 'EntityState', seq: seq++, simTime, source: id, entityId, entityType: 'GroundVehicle', entitySeq: entitySeq++,
        lat: ll.lat, lon: ll.lon, alt: 120, headingDeg: s.heading, speedMps: s.speed, velEnu: [s.ve, s.vn, 0], dr: 1 });
      sent = { ...s, at: now };
      sentCount++;
    }
    if (now - lastBeat >= 1000) {
      lastBeat = now;
      bus.send({ type: 'Heartbeat', seq: seq++, simTime, source: id, role: 'uut', wallMs: now, entities: [entityId] });
    }
    if (now - lastReport >= 5000) {
      console.log(`${running ? 'running' : 'holding'}  ${sentCount / 5} states/s`);
      sentCount = 0; lastReport = now;
    }
  }, 1000 / 60);
  process.on('SIGINT', async () => { await bus.send({ type: 'EntityRemove', seq: seq++, simTime, source: id, entityId }); process.exit(0); });
});
