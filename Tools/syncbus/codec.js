'use strict';
// SimSpark sync bus wire format v1 (Docs/SyncBus.md): encode / decode. No dependencies.

const MAGIC = 0x31425353;
const VERSION = 1;
const TYPES = { Heartbeat: 1, EntityState: 2, EntityRemove: 3, ClockSync: 4, Event: 5, Command: 6, EntityInfo: 7 };
const TYPE_NAMES = Object.fromEntries(Object.entries(TYPES).map(([k, v]) => [v, k]));
const CLOCK_STATES = ['Stopped', 'Running', 'Paused'];

class Writer {
  constructor() { this.buf = Buffer.alloc(1200); this.pos = 0; }
  need(n) { if (this.pos + n > this.buf.length) throw new Error('message exceeds 1200 bytes'); }
  u8(v) { this.need(1); this.buf.writeUInt8(v, this.pos); this.pos += 1; }
  u16(v) { this.need(2); this.buf.writeUInt16LE(v, this.pos); this.pos += 2; }
  u32(v) { this.need(4); this.buf.writeUInt32LE(v >>> 0, this.pos); this.pos += 4; }
  f32(v) { this.need(4); this.buf.writeFloatLE(v, this.pos); this.pos += 4; }
  f64(v) { this.need(8); this.buf.writeDoubleLE(v, this.pos); this.pos += 8; }
  str8(s) { const b = Buffer.from(String(s), 'utf8'); if (b.length > 255) throw new Error('string > 255 bytes'); this.u8(b.length); this.need(b.length); b.copy(this.buf, this.pos); this.pos += b.length; }
  str16(s) { const b = Buffer.from(String(s), 'utf8'); this.u16(b.length); this.need(b.length); b.copy(this.buf, this.pos); this.pos += b.length; }
  done() { return this.buf.subarray(0, this.pos); }
}

class Reader {
  constructor(buf) { this.buf = buf; this.pos = 0; }
  need(n) { if (this.pos + n > this.buf.length) throw new Error('truncated'); }
  u8() { this.need(1); return this.buf.readUInt8(this.pos++); }
  u16() { this.need(2); const v = this.buf.readUInt16LE(this.pos); this.pos += 2; return v; }
  u32() { this.need(4); const v = this.buf.readUInt32LE(this.pos); this.pos += 4; return v; }
  f32() { this.need(4); const v = this.buf.readFloatLE(this.pos); this.pos += 4; return v; }
  f64() { this.need(8); const v = this.buf.readDoubleLE(this.pos); this.pos += 8; return v; }
  str8() { const n = this.u8(); this.need(n); const s = this.buf.toString('utf8', this.pos, this.pos + n); this.pos += n; return s; }
  str16() { const n = this.u16(); this.need(n); const s = this.buf.toString('utf8', this.pos, this.pos + n); this.pos += n; return s; }
}

/** msg: { type: 'EntityState', seq, simTime, source, ...fields } -> Buffer */
function encode(msg) {
  const w = new Writer();
  const type = TYPES[msg.type];
  if (!type) throw new Error('unknown type ' + msg.type);
  w.u32(MAGIC); w.u8(VERSION); w.u8(type); w.u16(0); w.u32(msg.seq || 0); w.f64(msg.simTime || 0); w.str8(msg.source);
  switch (msg.type) {
    case 'Heartbeat':
      w.str8(msg.role || ''); w.f64(msg.wallMs || Date.now());
      w.u16((msg.entities || []).length); for (const id of msg.entities || []) w.str8(id);
      break;
    case 'EntityState':
      w.str8(msg.entityId); w.str8(msg.entityType || ''); w.u32(msg.entitySeq || 0);
      w.f64(msg.lat); w.f64(msg.lon); w.f64(msg.alt || 0);
      w.f32(msg.headingDeg || 0); w.f32(msg.pitchDeg || 0); w.f32(msg.rollDeg || 0); w.f32(msg.speedMps || 0);
      for (const v of msg.velEnu || [0, 0, 0]) w.f32(v);
      w.u8(msg.dr === undefined ? 1 : msg.dr);
      w.u8((msg.blocked ? 1 : 0) | (msg.routeComplete ? 2 : 0) | (msg.stale ? 4 : 0));
      break;
    case 'EntityRemove':
      w.str8(msg.entityId);
      break;
    case 'ClockSync':
      w.u8(Math.max(0, CLOCK_STATES.indexOf(msg.state))); w.f32(msg.timeScale || 1); w.f32(msg.fixedStepHz || 60); w.f64(msg.epochWallMs || 0);
      break;
    case 'Event':
      w.str16(JSON.stringify(msg.event || {}));
      break;
    case 'Command':
      w.str8(msg.target); w.str16(JSON.stringify(msg.command || {}));
      break;
    case 'EntityInfo':
      w.str8(msg.entityId); w.str8(msg.entityType || ''); w.str8(msg.model || '');
      for (const v of msg.bodyMin || [-2.25, -0.95, -0.5]) w.f32(v);
      for (const v of msg.bodyMax || [2.25, 0.95, 1.0]) w.f32(v);
      break;
  }
  return w.done();
}

/** Buffer -> message object, or null if not a v1 bus message. Throws on truncation. */
function decode(buf) {
  if (buf.length < 21 || buf.readUInt32LE(0) !== MAGIC || buf.readUInt8(4) !== VERSION) return null;
  const r = new Reader(buf);
  r.pos = 5;
  const typeId = r.u8(); r.u16();
  const msg = { type: TYPE_NAMES[typeId] || `Unknown(${typeId})`, seq: r.u32(), simTime: r.f64(), source: r.str8() };
  switch (msg.type) {
    case 'Heartbeat': {
      msg.role = r.str8(); msg.wallMs = r.f64();
      const n = r.u16(); msg.entities = []; for (let i = 0; i < n; i++) msg.entities.push(r.str8());
      break;
    }
    case 'EntityState': {
      msg.entityId = r.str8(); msg.entityType = r.str8(); msg.entitySeq = r.u32();
      msg.lat = r.f64(); msg.lon = r.f64(); msg.alt = r.f64();
      msg.headingDeg = r.f32(); msg.pitchDeg = r.f32(); msg.rollDeg = r.f32(); msg.speedMps = r.f32();
      msg.velEnu = [r.f32(), r.f32(), r.f32()];
      msg.dr = r.u8();
      const f = r.u8(); msg.blocked = !!(f & 1); msg.routeComplete = !!(f & 2); msg.stale = !!(f & 4);
      break;
    }
    case 'EntityRemove': msg.entityId = r.str8(); break;
    case 'ClockSync': msg.state = CLOCK_STATES[r.u8()] || 'Stopped'; msg.timeScale = r.f32(); msg.fixedStepHz = r.f32(); msg.epochWallMs = r.f64(); break;
    case 'Event': msg.event = JSON.parse(r.str16()); break;
    case 'Command': msg.target = r.str8(); msg.command = JSON.parse(r.str16()); break;
    case 'EntityInfo':
      msg.entityId = r.str8(); msg.entityType = r.str8(); msg.model = r.str8();
      msg.bodyMin = [r.f32(), r.f32(), r.f32()]; msg.bodyMax = [r.f32(), r.f32(), r.f32()];
      break;
  }
  return msg;
}

module.exports = { encode, decode, TYPES, MAGIC, VERSION, DEFAULT_GROUP: '239.192.77.1', DEFAULT_PORT: 7781 };
