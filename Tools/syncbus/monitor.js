#!/usr/bin/env node
'use strict';
// Sync bus monitor: shows participants, entities and message rates once a second.
//   node Tools/syncbus/monitor.js [--group 239.192.77.1] [--port 7781] [--iface <local ip>] [--raw]
const { joinBus } = require('./bus');

const arg = (name, def) => { const i = process.argv.indexOf('--' + name); return i > 0 ? process.argv[i + 1] : def; };
const raw = process.argv.includes('--raw');
const participants = new Map(); // id -> { role, last, msgs, bytes }
const entities = new Map(); // owner/id -> state
const bodies = new Map(); // owner/id -> EntityInfo

joinBus({
  group: arg('group'), port: arg('port') ? +arg('port') : undefined, iface: arg('iface'),
  onError: (err) => console.error('!', err.message),
  onMessage: (msg, rinfo, bytes) => {
    if (raw) console.log(rinfo.address, JSON.stringify(msg));
    const p = participants.get(msg.source) || { role: '?', msgs: 0, bytes: 0, from: rinfo.address };
    p.last = Date.now(); p.msgs++; p.bytes += bytes;
    if (msg.type === 'Heartbeat') p.role = msg.role;
    if (msg.type === 'ClockSync') p.clock = `${msg.state} T=${msg.simTime.toFixed(1)} x${msg.timeScale}`;
    participants.set(msg.source, p);
    if (msg.type === 'EntityState') {
      const key = `${msg.source}/${msg.entityId}`;
      const prev = entities.get(key);
      entities.set(key, Object.assign(msg, { at: Date.now(), rate: (prev ? prev.rate : 0) + 1 }));
    }
    if (msg.type === 'EntityInfo') bodies.set(`${msg.source}/${msg.entityId}`, msg);
    if (msg.type === 'EntityRemove') entities.delete(`${msg.source}/${msg.entityId}`);
  },
}).then(() => console.log('listening on the sync bus...'));

const bodyText = (b) => (b ? b.bodyMax.map((v, i) => (v - b.bodyMin[i]).toFixed(1)).join(' x ') + (b.model ? '  ' + b.model.split('/').pop() : '') : '-');

setInterval(() => {
  if (raw) return;
  const now = Date.now();
  const lines = ['participant            role          from             msg/s   kB/s   clock'];
  for (const [id, p] of participants) {
    const age = (now - p.last) / 1000;
    lines.push(`${id.padEnd(22)} ${p.role.padEnd(13)} ${p.from.padEnd(16)} ${String(p.msgs).padStart(5)} ${(p.bytes / 1024).toFixed(1).padStart(6)}   ${p.clock || ''}${age > 5 ? '   STALE' : ''}`);
    p.msgs = 0; p.bytes = 0;
  }
  lines.push('', 'entity                        lat          lon          hdg   speed  upd/s  age    body (L x W x H m)');
  for (const [key, e] of entities) {
    const age = (now - e.at) / 1000;
    if (age > 10) { entities.delete(key); continue; }
    lines.push(`${key.padEnd(28)} ${e.lat.toFixed(7)}  ${e.lon.toFixed(7)}  ${e.headingDeg.toFixed(0).padStart(4)}  ${e.speedMps.toFixed(1).padStart(5)}  ${String(e.rate).padStart(5)}  ${age.toFixed(1).padStart(4)}s${age > 5 ? ' STALE' : '      '} ${bodyText(bodies.get(key))}`);
    e.rate = 0;
  }
  console.clear();
  console.log(lines.join('\n'));
}, 1000);
