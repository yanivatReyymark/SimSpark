#!/usr/bin/env node
'use strict';
// A fake UUT simulator on the sync bus, for testing the generator without a real UUT.
// One vehicle, published with the Dead Reckoning rules of Docs/SyncBus.md, plus its body box
// (EntityInfo, every 2 s). It follows the master clock (moves only while ClockSync says
// Running); --free ignores the clock.
//
// Modes:
//   circle (default)       drives a circle:            [--center-e -20 --center-n -80] [--radius 30] [--speed 8]
//   --at E,N               parks at a point (metres from the scenario origin) [--heading 0]
//   --at-geo LAT,LON       the same with a geographic point (the Unreal panel's "Block selected")
//   --block Car_01         parks across the path of a generator entity, --ahead metres in front
//                          of where it is when first heard (default 20): Car_01 should stop
//                          about 1 m before the ghost (Blocked event "UUT_01 @ uut-test")
//
// "Sensor" check: once a second it prints the gap between its body and the nearest foreign
// entity (body boxes from their EntityInfo) and CONTACT if the boxes overlap.
//
//   node Tools/syncbus/sim-participant.js [--id uut-test] [--entity UUT_01] [--free] [mode]
const { joinBus } = require('./bus');
const { frame } = require('./geo');
const { corners, gap } = require('./body');

const arg = (name, def) => { const i = process.argv.indexOf('--' + name); return i > 0 ? process.argv[i + 1] : def; };
const id = arg('id', 'uut-test');
const entityId = arg('entity', 'UUT_01');
const center = { e: +arg('center-e', -20), n: +arg('center-n', -80) };
const radius = +arg('radius', 30);
const speed = +arg('speed', 8);
const free = process.argv.includes('--free');
const atArg = arg('at');
const atGeoArg = arg('at-geo');
const blockTarget = arg('block');
const ahead = +arg('ahead', 20);
const geo = frame();

const BODY = { min: [-2.3, -1.0, -0.4], max: [2.3, 1.0, 1.2] }; // L 4.6 x W 2.0 x H 1.6 m
const DEFAULT_BODY = { min: [-2.25, -0.95, -0.5], max: [2.25, 0.95, 1.0] };

let mode = 'circle';
let parked = null; // { e, n, heading }
if (atGeoArg) {
  const [lat, lon] = atGeoArg.split(',').map(Number);
  parked = { ...geo.toEN(lat, lon), heading: +arg('heading', 0) };
  mode = 'at';
} else if (atArg) {
  const [e, n] = atArg.split(',').map(Number);
  parked = { e, n, heading: +arg('heading', 0) };
  mode = 'at';
} else if (blockTarget) {
  mode = 'block';
}

let seq = 0, entitySeq = 0, simTime = 0, angle = 0, running = free, lastClock = 0;
let sent = null; // last sent state, for dead reckoning
const mySeqs = new Set(); // recent entitySeq values we sent
let warnedDuplicate = false;
const foreign = new Map(); // owner/id -> { at, e, n, heading, entityId }
const bodies = new Map(); // owner/id -> { min, max }

function state() {
  if (parked) return { e: parked.e, n: parked.n, ve: 0, vn: 0, heading: parked.heading, speed: 0 };
  if (mode === 'block') return null; // waiting for the target
  const e = center.e + radius * Math.cos(angle), n = center.n + radius * Math.sin(angle);
  const moving = running && speed > 0;
  const dir = angle + Math.PI / 2; // counter-clockwise tangent
  const ve = moving ? speed * Math.cos(dir) : 0, vn = moving ? speed * Math.sin(dir) : 0;
  const heading = ((90 - (dir * 180) / Math.PI) % 360 + 360) % 360;
  return { e, n, ve, vn, heading, speed: moving ? speed : 0 };
}

joinBus({
  onMessage: (msg) => {
    if (msg.source === id) {
      // our own messages come back (multicast loopback); one we did not send = a second copy with this id
      if (msg.type === 'EntityState' && !mySeqs.has(msg.entitySeq) && !warnedDuplicate) {
        warnedDuplicate = true;
        console.log(`WARNING: another process publishes as ${id} - stop it or use --id`);
      }
      return;
    }
    if (msg.type === 'ClockSync' && !free) { running = msg.state === 'Running'; lastClock = Date.now(); simTime = msg.simTime; }
    const key = `${msg.source}/${msg.entityId}`;
    if (msg.type === 'EntityState') {
      const f = { at: Date.now(), heading: msg.headingDeg, entityId: msg.entityId, ...geo.toEN(msg.lat, msg.lon) };
      foreign.set(key, f);
      if (mode === 'block' && !parked && msg.entityId === blockTarget) {
        const h = (msg.headingDeg * Math.PI) / 180;
        parked = { e: f.e + Math.sin(h) * ahead, n: f.n + Math.cos(h) * ahead, heading: (msg.headingDeg + 90) % 360 };
        console.log(`${id}: ${blockTarget} heard at E${f.e.toFixed(1)} N${f.n.toFixed(1)} heading ${msg.headingDeg.toFixed(0)} - parking ${entityId} across its path ${ahead} m ahead (E${parked.e.toFixed(1)} N${parked.n.toFixed(1)})`);
      }
    }
    if (msg.type === 'EntityInfo') bodies.set(key, { min: msg.bodyMin, max: msg.bodyMax });
    if (msg.type === 'EntityRemove') { foreign.delete(key); bodies.delete(key); }
  },
}).then((bus) => {
  const what = mode === 'circle' ? `circle r=${radius} m around E${center.e} N${center.n}, ${speed} m/s`
    : mode === 'at' ? `parked at E${parked.e.toFixed(1)} N${parked.n.toFixed(1)}, heading ${parked.heading}`
    : `waiting for ${blockTarget} to park ${ahead} m in front of it`;
  console.log(`${id}: publishing ${entityId} (${what})${free ? ' free-running' : ', follows the master clock'}`);
  const dt = 1 / 60;
  let lastBeat = 0, lastInfo = 0, sentCount = 0, lastReport = Date.now(), lastSensor = 0;
  setInterval(() => {
    if (!free && Date.now() - lastClock > 3000) running = false; // no master: hold still
    if (running && mode === 'circle') { angle += (speed / radius) * dt; simTime += dt; }
    const s = state();
    const now = Date.now();

    if (s) {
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
        mySeqs.add(entitySeq);
        if (mySeqs.size > 2000) mySeqs.delete(mySeqs.values().next().value);
        bus.send({ type: 'EntityState', seq: seq++, simTime, source: id, entityId, entityType: 'GroundVehicle', entitySeq: entitySeq++,
          lat: ll.lat, lon: ll.lon, alt: 120, headingDeg: s.heading, speedMps: s.speed, velEnu: [s.ve, s.vn, 0], dr: s.speed > 0 ? 1 : 0 });
        sent = { ...s, at: now };
        sentCount++;
      }
      if (now - lastInfo >= 2000) {
        lastInfo = now;
        bus.send({ type: 'EntityInfo', seq: seq++, simTime, source: id, entityId, entityType: 'GroundVehicle', model: '', bodyMin: BODY.min, bodyMax: BODY.max });
      }
      // "sensor": nearest foreign body
      if (now - lastSensor >= 1000) {
        lastSensor = now;
        const mine = corners(s, BODY);
        let nearest = null;
        for (const [key, f] of foreign) {
          if (now - f.at > 5000) continue;
          const g = gap(mine, corners(f, bodies.get(key) || DEFAULT_BODY));
          if (!nearest || g < nearest.gap) nearest = { key, gap: g };
        }
        if (nearest && nearest.gap < 15) console.log(nearest.gap <= 0 ? `CONTACT with ${nearest.key}` : `nearest ${nearest.key}: ${nearest.gap.toFixed(2)} m`);
      }
    }
    if (now - lastBeat >= 1000) {
      lastBeat = now;
      bus.send({ type: 'Heartbeat', seq: seq++, simTime, source: id, role: 'uut', wallMs: now, entities: s ? [entityId] : [] });
    }
    if (now - lastReport >= 5000) {
      console.log(`${s ? (running || mode !== 'circle' ? 'running' : 'holding') : 'waiting'}  ${sentCount / 5} states/s`);
      sentCount = 0; lastReport = now;
    }
  }, 1000 / 60);
  const quit = async () => { await bus.send({ type: 'EntityRemove', seq: seq++, simTime, source: id, entityId }); process.exit(0); };
  process.on('SIGINT', quit);
  // "q" on stdin (the Unreal panel's Stop button, or typed + Enter) - leave the bus cleanly
  process.stdin.on('data', (d) => { if (/q/i.test(String(d))) quit(); });
  process.stdin.on('error', () => {});
});

