'use strict';
// Users (scrypt-hashed passwords in a JSON file) and signed session cookies. No npm dependencies.

const crypto = require('crypto');
const fs = require('fs');
const path = require('path');
const { ROLES } = require('./permissions');

const COOKIE = 'simspark_session';

class Auth {
  constructor(dataDir, sessionHours = 12) {
    this.dataDir = dataDir;
    this.usersFile = path.join(dataDir, 'users.json');
    this.sessionMs = sessionHours * 3600 * 1000;
    fs.mkdirSync(dataDir, { recursive: true });

    const secretFile = path.join(dataDir, 'secret.key');
    if (!fs.existsSync(secretFile)) fs.writeFileSync(secretFile, crypto.randomBytes(32).toString('hex'), { mode: 0o600 });
    this.secret = Buffer.from(fs.readFileSync(secretFile, 'utf8').trim(), 'hex');

    this.failures = new Map(); // ip -> { count, until }
  }

  // ---- users

  _read() {
    if (!fs.existsSync(this.usersFile)) return { users: {} };
    return JSON.parse(fs.readFileSync(this.usersFile, 'utf8'));
  }

  _write(data) {
    const tmp = this.usersFile + '.tmp';
    fs.writeFileSync(tmp, JSON.stringify(data, null, 2), { mode: 0o600 });
    fs.renameSync(tmp, this.usersFile);
  }

  listUsers() {
    const users = this._read().users;
    return Object.keys(users)
      .sort()
      .map((name) => ({ name, role: users[name].role, created: users[name].created }));
  }

  getUser(name) {
    const user = this._read().users[name];
    return user ? { name, role: user.role } : null;
  }

  setUser(name, password, role) {
    if (!/^[A-Za-z0-9._-]{2,32}$/.test(name)) throw new Error('user name: 2-32 letters, digits, . _ -');
    if (!ROLES.includes(role)) throw new Error(`role must be one of: ${ROLES.join(', ')}`);
    if (typeof password !== 'string' || password.length < 8) throw new Error('password: at least 8 characters');

    const data = this._read();
    const salt = crypto.randomBytes(16);
    const hash = crypto.scryptSync(password, salt, 64);
    const existing = data.users[name];
    data.users[name] = {
      role,
      salt: salt.toString('hex'),
      hash: hash.toString('hex'),
      created: existing ? existing.created : new Date().toISOString(),
    };
    this._write(data);
  }

  deleteUser(name) {
    const data = this._read();
    if (!data.users[name]) return false;
    delete data.users[name];
    this._write(data);
    return true;
  }

  /** Returns { name, role } or null. Throttles repeated failures per address. */
  verify(name, password, ip) {
    const now = Date.now();
    const fail = this.failures.get(ip);
    if (fail && fail.until > now) return { blocked: true };

    const record = this._read().users[name];
    let ok = false;
    if (record && typeof password === 'string') {
      const hash = crypto.scryptSync(password, Buffer.from(record.salt, 'hex'), 64);
      ok = crypto.timingSafeEqual(hash, Buffer.from(record.hash, 'hex'));
    } else {
      crypto.scryptSync('x', 'timing-equaliser', 64); // same cost for unknown users
    }

    if (!ok) {
      const entry = fail || { count: 0, until: 0 };
      if (entry.until && entry.until <= now) entry.until = 0; // block expired
      entry.count += 1;
      if (entry.count >= 5) {
        entry.until = now + 60 * 1000;
        entry.count = 0;
      }
      this.failures.set(ip, entry);
      return null;
    }
    this.failures.delete(ip);
    return { name, role: record.role };
  }

  // ---- sessions

  _sign(payload) {
    return crypto.createHmac('sha256', this.secret).update(payload).digest('base64url');
  }

  issue(user) {
    const payload = Buffer.from(JSON.stringify({ u: user.name, exp: Date.now() + this.sessionMs })).toString('base64url');
    return `${payload}.${this._sign(payload)}`;
  }

  /** Session from a Cookie header -> current { name, role } (role re-read, so changes apply at once), or null. */
  fromCookie(cookieHeader) {
    const token = parseCookies(cookieHeader)[COOKIE];
    if (!token) return null;
    const [payload, signature] = token.split('.');
    if (!payload || !signature) return null;

    const expected = Buffer.from(this._sign(payload));
    const given = Buffer.from(signature);
    if (expected.length !== given.length || !crypto.timingSafeEqual(expected, given)) return null;

    let data;
    try {
      data = JSON.parse(Buffer.from(payload, 'base64url').toString('utf8'));
    } catch (_) {
      return null;
    }
    if (!data || data.exp < Date.now()) return null;
    return this.getUser(data.u);
  }

  cookieHeader(token, secure) {
    const maxAge = Math.floor(this.sessionMs / 1000);
    return `${COOKIE}=${token}; Path=/; HttpOnly; SameSite=Strict; Max-Age=${maxAge}${secure ? '; Secure' : ''}`;
  }

  clearCookieHeader(secure) {
    return `${COOKIE}=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0${secure ? '; Secure' : ''}`;
  }
}

function parseCookies(header) {
  const out = {};
  for (const part of (header || '').split(';')) {
    const i = part.indexOf('=');
    if (i > 0) out[part.slice(0, i).trim()] = part.slice(i + 1).trim();
  }
  return out;
}

module.exports = { Auth };
