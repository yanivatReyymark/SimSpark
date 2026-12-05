#!/usr/bin/env node
'use strict';
// Stand-in for the Unreal generator's Scenario API, for testing the gateway without Unreal.
//   node tools/mock-generator.js [port]          (default 7780)
// One entity drives east at its cruise speed while the clock runs.

const http = require('http');
const { acceptUpgrade } = require('../lib/ws');

function startMockGenerator(port = 7780, { token = '' } = {}) {
  const received = [];
  const clients = new Set();
  let state = 'Stopped', simTime = 0, timeScale = 1, streamMode = false;
  const entity = { id: 'Car_01', lat: 32.5545, lon: 35.0324, cruise: 8, mobility: 'road', order: '', routineOn: true, heading: 90, route: [{ lat: 32.555, lon: 35.033 }] };
  // entities added / removed during the run, until 'saved'
  let added = [];
  let removedUnsaved = [];
  let startup = { name: '', loadOnPlay: false };

  const scenarioDoc = () => ({
    format: 'ScenarioForge/1', name: 'live', map: '/Game/Mock',
    entities: [{ id: entity.id, type: 'GroundVehicle', speedMps: entity.cruise, mobility: entity.mobility, start: { lat: 32.5545, lon: 35.0324, headingDeg: entity.heading }, route: entity.route.map((p) => ({ ...p })) },
      ...added.map((a) => ({ id: a.id, type: 'GroundVehicle', speedMps: 8, mobility: 'road', route: [], unsaved: !a.saved, copyOf: a.copyOf }))],
    removedUnsaved: [...removedUnsaved],
    startup: { ...startup },
    mobilityProfiles: [{ name: 'road', label: 'Road vehicle' }, { name: 'offroad', label: 'Off-road vehicle' }, { name: 'foot', label: 'Person on foot' }],
    behaviorKinds: [{ kind: 'moveTo', label: 'Move to', needs: 'point' }, { kind: 'hold', label: 'Hold', needs: 'none' }, { kind: 'escort', label: 'Escort', needs: 'entity' }, { kind: 'shuttle', label: 'Shuttle on route', needs: 'none' }, { kind: 'roam', label: 'Roam around', needs: 'none' }],
  });
  const entityState = () => ({
    entityId: entity.id, entityType: 'GroundVehicle', ownerId: 'generator', seq: 0, simTime,
    lat: entity.lat, lon: entity.lon, alt: 115, headingDeg: 90, speedMps: state === 'Running' ? entity.cruise : 0,
    route: { index: 0, count: entity.route.length, complete: false },
    motion: { blocked: false, cruiseMps: entity.cruise, usePathPlanning: true, avoidObstacles: true, loopRoute: false, mobility: entity.mobility, pathStatus: entity.mobility + ' path: 5 pts, 120 m' },
    behavior: { routine: 'none', routineOn: entity.routineOn, order: entity.order, detail: entity.order, orders: ['moveTo', 'hold', 'escort', 'shuttle'] },
  });
  const clock = () => ({ state, simTime, timeScale, fixedStepHz: 60, masterId: 'generator' });
  const envelope = (type, body, id) => JSON.stringify(Object.assign({ v: 1, type, ts: Date.now(), body }, id ? { id } : {}));

  const server = http.createServer((req, res) => res.end('mock generator'));
  server.on('upgrade', (req, socket) => {
    const ws = acceptUpgrade(req, socket);
    if (!ws) return;
    const client = { ws, ready: false };
    clients.add(client);
    ws.on('close', () => clients.delete(client));
    ws.on('message', (text) => {
      const msg = JSON.parse(text);
      const b = msg.body || {};
      received.push(msg);
      const ack = (extra = {}) => ws.send(envelope('ack', Object.assign({ command: msg.type }, extra), msg.id));
      switch (msg.type) {
        case 'hello':
          if (token && b.token !== token) return ws.send(envelope('error', { code: 'unauthorized', message: 'operator token required' }, msg.id));
          client.ready = true;
          return ws.send(envelope('welcome', { participantId: 'generator', role: b.role, apiVersion: 1, scenario: scenarioDoc(), clock: clock(), entities: [entityState()], scenarios: ['a', 'b'] }, msg.id));
        case 'clock.play': state = 'Running'; return ack();
        case 'clock.pause': state = 'Paused'; return ack();
        case 'clock.stop': state = 'Stopped'; simTime = 0; return ack();
        case 'clock.setTimeScale': timeScale = b.timeScale; return ack();
        case 'entity.setMotion':
          if (typeof b.speedMps === 'number') entity.cruise = b.speedMps;
          if (typeof b.mobility === 'string') entity.mobility = b.mobility;
          return ack();
        case 'route.add':
          entity.route.push({ lat: b.lat, lon: b.lon });
          ack();
          return broadcast(envelope('scenario', scenarioDoc()));
        case 'route.move':
          if (!entity.route[b.index]) return ws.send(envelope('error', { code: 'bad_request', message: `no waypoint ${b.index}` }, msg.id));
          entity.route[b.index] = { lat: b.lat, lon: b.lon };
          ack();
          return broadcast(envelope('scenario', scenarioDoc()));
        case 'route.remove':
          entity.route.splice(b.index, 1);
          ack();
          return broadcast(envelope('scenario', scenarioDoc()));
        case 'route.clear':
          entity.route = [];
          ack();
          return broadcast(envelope('scenario', scenarioDoc()));
        case 'scenario.list': return ack({ scenarios: ['a', 'b'] });
        case 'scenario.save':
          added.forEach((a) => (a.saved = true));
          startup = { name: b.name, loadOnPlay: startup.name ? startup.loadOnPlay : true };
          removedUnsaved = [];
          ack({ message: `Saved ${b.name}` });
          return broadcast(envelope('scenario', scenarioDoc()));
        case 'entity.add': {
          const id = `Car_${String(added.length + 2).padStart(2, '0')}`;
          added.push({ id, lat: b.lat, lon: b.lon, copyOf: b.copyOf, saved: false });
          ack({ entityId: id });
          return broadcast(envelope('scenario', scenarioDoc()));
        }
        case 'entity.remove': {
          const i = added.findIndex((a) => a.id === b.entityId);
          if (i >= 0) { if (added[i].saved) removedUnsaved.push(b.entityId); added.splice(i, 1); }
          ack({ removed: b.entityId });
          return broadcast(envelope('scenario', scenarioDoc()));
        }
        case 'view.streamMode':
          streamMode = b.on !== false;
          return ack({ on: streamMode });
        case 'view.edit': return ack({ addPoints: !!b.addPoints && !!b.entityId });
        case 'scenario.setStartup':
          startup.loadOnPlay = !!b.loadOnPlay;
          ack(startup);
          return broadcast(envelope('scenario', scenarioDoc()));
        case 'entity.setStartPose':
          entity.heading = b.headingDeg;
          ack();
          return broadcast(envelope('scenario', scenarioDoc()));
        case 'entity.order': entity.order = b.kind; return ack();
        case 'entity.cancelOrder': entity.order = ''; return ack();
        case 'entity.setRoutine': entity.routineOn = !!b.on; return ack();
        case 'view.keyboard': return ack({ refocused: false });
        default: return ws.send(envelope('error', { code: 'bad_request', message: `unknown command '${msg.type}'` }, msg.id));
      }
    });
  });

  function broadcast(text) {
    for (const c of clients) if (c.ready) c.ws.send(text);
  }

  const timer = setInterval(() => {
    if (state === 'Running') {
      simTime += 0.1 * timeScale;
      entity.lon += (entity.cruise * 0.1 * timeScale) / 94000;
    }
    broadcast(envelope('state', { clock: clock(), entities: [entityState(), ...added.map((a) => ({ ...entityState(), entityId: a.id, lat: a.lat, lon: a.lon, route: { index: 0, count: 0, complete: false } }))] }));
    // like Unreal while its picture is streamed: camera, footprint and where the names are on screen
    if (streamMode)
      broadcast(envelope('view', {
        cam: { lat: 32.553, lon: 35.031, alt: 220 }, viewW: 1280, viewH: 720, hfovDeg: 90,
        footprint: [{ lat: 32.5535, lon: 35.0315 }, { lat: 32.5535, lon: 35.0325 }, { lat: 32.556, lon: 35.035 }, { lat: 32.556, lon: 35.029 }],
        labels: [{ id: entity.id, x: 0.5, y: 0.4, dist: 120 }],
      }));
  }, 100);

  return new Promise((resolve) =>
    server.listen(port, '127.0.0.1', () =>
      resolve({
        received,
        close: () => new Promise((done) => { clearInterval(timer); for (const c of clients) c.ws.close(); server.close(() => done()); }),
      })
    )
  );
}

if (require.main === module) {
  const port = +(process.argv[2] || 7780);
  startMockGenerator(port).then(() => console.log(`mock generator on ws://127.0.0.1:${port}`));
}

module.exports = { startMockGenerator };
