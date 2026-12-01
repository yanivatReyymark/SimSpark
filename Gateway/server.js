#!/usr/bin/env node
'use strict';
// SimSpark Web gateway (Docs/ScenarioAPI.md, step 3.3).
//
// Browsers log in here (HTTPS, users and roles) and talk to one WebSocket endpoint, /api.
// The gateway holds a single connection to the generator's Scenario API, caches the latest
// scenario / clock / entities, fans state and events out to every browser, checks each
// command against the user's role, forwards it and routes the reply back.
//
// Node.js 22 or later, no npm packages (copy the folder to a closed network as is).
//
//   node server.js                       run (config.json, else config.example.json)
//   node server.js adduser <name> <role> add or update a user (asks for the password)
//   node server.js deluser <name>
//   node server.js users

const fs = require('fs');
const path = require('path');
const http = require('http');
const https = require('https');
const net = require('net');
const readline = require('readline');
const { acceptUpgrade, rejectUpgrade } = require('./lib/ws');
const { Auth } = require('./lib/auth');
const { ROLES, rank, canRun } = require('./lib/permissions');
const { PixelStream } = require('./lib/pixelstream');

const ROOT = __dirname;
const PUBLIC = path.join(ROOT, 'public');
const COMMAND_TIMEOUT_MS = 10000;

// ---------------------------------------------------------------------------
// config

function loadConfig() {
  const file = process.env.SIMSPARK_GATEWAY_CONFIG || (fs.existsSync(path.join(ROOT, 'config.json')) ? path.join(ROOT, 'config.json') : path.join(ROOT, 'config.example.json'));
  const config = JSON.parse(fs.readFileSync(file, 'utf8'));
  config.file = file;
  config.listen = Object.assign({ host: '0.0.0.0', port: 8443 }, config.listen);
  config.generator = Object.assign({ url: 'ws://127.0.0.1:7780/scenario', token: '' }, config.generator);
  config.dataDir = path.resolve(path.dirname(file), config.dataDir || 'data');
  config.sessionHours = config.sessionHours || 12;
  config.pixelStreaming = Object.assign({ url: 'http://127.0.0.1:80', page: 'uiless.html' }, config.pixelStreaming);
  return config;
}

// ---------------------------------------------------------------------------
// command line user management

async function runCli(config, args) {
  const auth = new Auth(config.dataDir, config.sessionHours);
  const [command, name, role] = args;

  if (command === 'users') {
    const users = auth.listUsers();
    if (!users.length) console.log('no users yet: node server.js adduser <name> <role>');
    for (const u of users) console.log(`${u.name.padEnd(20)} ${u.role}`);
    return;
  }
  if (command === 'deluser') {
    console.log(auth.deleteUser(name) ? `deleted ${name}` : `no user ${name}`);
    return;
  }
  if (command === 'adduser') {
    if (!name || !ROLES.includes(role)) {
      console.log(`usage: node server.js adduser <name> <${ROLES.join('|')}>`);
      process.exitCode = 1;
      return;
    }
    const password = process.env.SIMSPARK_PASSWORD || (await ask(`password for ${name}: `));
    auth.setUser(name, password, role);
    console.log(`saved ${name} (${role})`);
    return;
  }
  console.log('commands: adduser <name> <role> | deluser <name> | users');
  process.exitCode = 1;
}

function ask(question) {
  const rl = readline.createInterface({ input: process.stdin, output: process.stdout });
  return new Promise((resolve) => rl.question(question, (answer) => (rl.close(), resolve(answer))));
}

// ---------------------------------------------------------------------------
// gateway

class Gateway {
  constructor(config) {
    this.config = config;
    this.auth = new Auth(config.dataDir, config.sessionHours);
    this.tls = this._loadTls();
    this.clients = new Set(); // { ws, user, ip }
    this.pending = new Map(); // upstream id -> { client, id, type, at }
    this.nextUpstreamId = 1;
    this.cache = { ready: false, scenario: null, clock: null, entities: [], scenarios: [], apiVersion: 1 };
    this.upstream = null;
    this.upstreamReady = false;
    this.reconnectMs = 1000;
    this.auditFile = path.join(config.dataDir, 'audit.log');
    this.pixelStream = new PixelStream(config.pixelStreaming);
  }

  _loadTls() {
    const tls = this.config.tls || {};
    const resolve = (p) => p && path.resolve(path.dirname(this.config.file), p);
    const pfx = resolve(tls.pfx);
    if (pfx && fs.existsSync(pfx)) {
      const options = { pfx: fs.readFileSync(pfx), passphrase: tls.passphrase || '' };
      try {
        require('tls').createSecureContext(options);
      } catch (err) {
        console.log(`[gateway] cannot use ${tls.pfx}: ${err.message} (wrong tls.passphrase?) - falling back to HTTP`);
        return null;
      }
      return options;
    }
    const cert = resolve(tls.cert);
    const key = resolve(tls.key);
    if (cert && key && fs.existsSync(cert) && fs.existsSync(key)) return { cert: fs.readFileSync(cert), key: fs.readFileSync(key) };
    return null;
  }

  start() {
    const handler = (req, res) => this._http(req, res).catch((err) => this._json(res, 500, { error: String(err.message || err) }));
    this.server = this.tls ? https.createServer(this.tls, handler) : http.createServer(handler);
    this.server.on('upgrade', (req, socket, head) => this._upgrade(req, socket, head));
    this.server.on('tlsClientError', (err) => console.log(`[gateway] TLS handshake failed: ${err.code || err.message}`));

    // With TLS, the same port also answers plain http:// with a redirect to https://
    // (a browser opened on http://host:8443 would otherwise get an empty reply).
    let listener = this.server;
    if (this.tls) {
      const redirect = http.createServer((req, res) => {
        res.writeHead(301, { Location: `https://${req.headers.host || 'localhost'}${req.url}` });
        res.end();
      });
      listener = net.createServer((socket) => {
        socket.once('readable', () => {
          const first = socket.read(1);
          if (!first) return socket.destroy();
          socket.unshift(first);
          (first[0] === 0x16 ? this.server : redirect).emit('connection', socket);
        });
      });
      this.listener = listener;
    }

    let retries = 0;
    listener.on('error', (err) => {
      // a gateway restarting itself: the old one may still be letting go of the port
      if (err.code === 'EADDRINUSE' && retries++ < 10) return void setTimeout(() => listener.listen(this.config.listen.port, this.config.listen.host), 500);
      console.log(`[gateway] cannot listen on port ${this.config.listen.port}: ${err.code === 'EADDRINUSE' ? 'already in use (another gateway running?)' : err.message}`);
      process.exitCode = 1;
    });
    listener.listen(this.config.listen.port, this.config.listen.host, () => {
      const scheme = this.tls ? 'https' : 'http';
      console.log(`[gateway] listening on ${scheme}://${this.config.listen.host}:${this.config.listen.port}  (config ${path.basename(this.config.file)})`);
      console.log(`[gateway] open ${scheme}://localhost:${this.config.listen.port} on this PC`);
      if (this.tls) console.log('[gateway] HTTPS with a self-signed certificate: the browser warns once - choose Advanced > Continue');
      if (!this.tls) console.log('[gateway] WARNING: no TLS certificate configured - serving plain HTTP (see README)');
      if (!this.auth.listUsers().length) console.log('[gateway] no users yet: node server.js adduser <name> admin');
    });

    this._connectUpstream();
    this.timer = setInterval(() => this._housekeeping(), 1000);
  }

  stop() {
    clearInterval(this.timer);
    this.stopping = true;
    if (this.upstream) this.upstream.close();
    for (const c of this.clients) c.ws.close(1001);
    this.server.close();
    if (this.listener) this.listener.close();
  }

  // ---- HTTP

  async _http(req, res) {
    const url = new URL(req.url, 'http://x');
    const ip = req.socket.remoteAddress;
    const user = this.auth.fromCookie(req.headers.cookie);
    const secure = !!this.tls;

    if (url.pathname === '/api/login' && req.method === 'POST') {
      const body = await readJson(req);
      const result = this.auth.verify(String(body.name || ''), String(body.password || ''), ip);
      if (result && result.blocked) return this._json(res, 429, { error: 'too many attempts, wait a minute' });
      if (!result) {
        this._audit({ user: body.name, ip, type: 'login.failed' });
        return this._json(res, 401, { error: 'wrong user name or password' });
      }
      this._audit({ user: result.name, ip, type: 'login' });
      res.setHeader('Set-Cookie', this.auth.cookieHeader(this.auth.issue(result), secure));
      return this._json(res, 200, { user: result.name, role: result.role });
    }

    if (url.pathname === '/api/logout' && req.method === 'POST') {
      res.setHeader('Set-Cookie', this.auth.clearCookieHeader(secure));
      return this._json(res, 200, {});
    }

    // for monitoring (no session needed, no details)
    if (url.pathname === '/api/health') {
      return this._json(res, 200, { ok: true, generator: this.upstreamReady, browsers: this.clients.size, uptimeS: Math.round(process.uptime()) });
    }

    if (url.pathname === '/api/me') {
      if (!user) return this._json(res, 401, { error: 'not logged in' });
      return this._json(res, 200, { user: user.name, role: user.role, generator: this.upstreamReady });
    }

    if (url.pathname === '/api/users' || url.pathname.startsWith('/api/users/')) {
      if (!user || user.role !== 'admin') return this._json(res, 403, { error: 'admin only' });
      if (req.method === 'GET') return this._json(res, 200, { users: this.auth.listUsers(), roles: ROLES });
      if (req.method === 'POST') {
        const body = await readJson(req);
        try {
          this.auth.setUser(String(body.name || ''), body.password, String(body.role || ''));
        } catch (err) {
          return this._json(res, 400, { error: err.message });
        }
        this._audit({ user: user.name, ip, type: 'users.set', body: { name: body.name, role: body.role } });
        return this._json(res, 200, { users: this.auth.listUsers() });
      }
      if (req.method === 'DELETE') {
        const name = decodeURIComponent(url.pathname.slice('/api/users/'.length));
        if (name === user.name) return this._json(res, 400, { error: 'cannot delete yourself' });
        this.auth.deleteUser(name);
        this._audit({ user: user.name, ip, type: 'users.delete', body: { name } });
        return this._json(res, 200, { users: this.auth.listUsers() });
      }
    }

    // Unreal 3D view (Pixel Streaming): is it running, and its player page under /ps/
    if (url.pathname === '/api/ps/status') {
      if (!user) return this._json(res, 401, { error: 'not logged in' });
      return this._json(res, 200, await this.pixelStream.probe());
    }
    if (url.pathname.startsWith('/ps/')) {
      if (!user) {
        res.writeHead(401, { 'Content-Type': 'text/plain' });
        return res.end('not logged in');
      }
      return this.pixelStream.proxyHttp(req, res, url.pathname.slice(3) + url.search);
    }

    if (url.pathname === '/api/maps') {
      if (!user) return this._json(res, 401, { error: 'not logged in' });
      return this._json(res, 200, { maps: this._listMaps() });
    }

    const georefMatch = url.pathname.match(/^\/api\/maps\/([A-Za-z0-9_-]+)\/georef$/);
    if (georefMatch && req.method === 'POST') {
      if (!user || user.role !== 'admin') return this._json(res, 403, { error: 'admin only' });
      const id = georefMatch[1];
      if (!this._listMaps().some((m) => m.id === id)) return this._json(res, 404, { error: 'no such map' });
      const body = await readJson(req);
      const affine = body.affine;
      if (!Array.isArray(affine) || affine.length !== 6 || !affine.every(Number.isFinite)) return this._json(res, 400, { error: 'affine: 6 numbers' });
      const dir = path.join(this.config.dataDir, 'maps');
      fs.mkdirSync(dir, { recursive: true });
      const record = { affine, points: Array.isArray(body.points) ? body.points.slice(0, 50) : [], rmsM: body.rmsM, by: user.name, at: new Date().toISOString() };
      fs.writeFileSync(path.join(dir, `${id}.json`), JSON.stringify(record, null, 2));
      this._audit({ user: user.name, ip, type: 'map.georef', body: { id, rmsM: body.rmsM, points: record.points.length } });
      return this._json(res, 200, { maps: this._listMaps() });
    }
    if (georefMatch && req.method === 'DELETE') {
      if (!user || user.role !== 'admin') return this._json(res, 403, { error: 'admin only' });
      fs.rmSync(path.join(this.config.dataDir, 'maps', `${georefMatch[1]}.json`), { force: true });
      this._audit({ user: user.name, ip, type: 'map.georef.reset', body: { id: georefMatch[1] } });
      return this._json(res, 200, { maps: this._listMaps() });
    }

    // saved panel layouts of the web page, one file per user (step 5.2)
    if (url.pathname === '/api/layouts') {
      if (!user) return this._json(res, 401, { error: 'not logged in' });
      const dir = path.join(this.config.dataDir, 'layouts');
      const file = path.join(dir, `${user.name.replace(/[^A-Za-z0-9_.-]/g, '_')}.json`);
      if (req.method === 'GET') {
        let doc = { layouts: {}, last: null };
        try { doc = JSON.parse(fs.readFileSync(file, 'utf8')); } catch (err) { /* none yet */ }
        return this._json(res, 200, doc);
      }
      if (req.method === 'PUT') {
        const body = await readJson(req);
        if (!body || typeof body !== 'object' || typeof body.layouts !== 'object') return this._json(res, 400, { error: 'layouts: object' });
        const text = JSON.stringify({ layouts: body.layouts, last: body.last || null, at: new Date().toISOString() });
        if (text.length > 512 * 1024) return this._json(res, 413, { error: 'layouts too big' });
        fs.mkdirSync(dir, { recursive: true });
        fs.writeFileSync(file + '.tmp', text);
        fs.renameSync(file + '.tmp', file);
        return this._json(res, 200, { ok: true });
      }
    }

    if (url.pathname.startsWith('/api/')) return this._json(res, 404, { error: 'not found' });

    // map imagery only for logged-in users
    if (url.pathname.startsWith('/maps/') && !user) {
      res.writeHead(401, { 'Content-Type': 'text/plain' });
      return res.end('not logged in');
    }

    // static files; the app itself needs a session
    // the original interface was retired; old bookmarks land on the main page
    if (url.pathname === '/classic.html') {
      res.writeHead(302, { Location: '/' });
      return res.end();
    }
    let file = url.pathname === '/' ? '/index.html' : url.pathname;
    if (file === '/index.html' && !user) {
      res.writeHead(302, { Location: '/login.html' });
      return res.end();
    }
    const full = path.normalize(path.join(PUBLIC, file));
    if (!full.startsWith(PUBLIC + path.sep) || !fs.existsSync(full) || fs.statSync(full).isDirectory()) {
      res.writeHead(404, { 'Content-Type': 'text/plain' });
      return res.end('not found');
    }
    const cache = url.pathname.startsWith('/maps/') && full.endsWith('.jpg') ? 'private, max-age=86400' : 'no-cache';
    res.writeHead(200, Object.assign({ 'Content-Type': contentType(full), 'Cache-Control': cache }, securityHeaders()));
    fs.createReadStream(full).pipe(res);
  }

  /** Maps under public/maps/<id>/map.json, with any saved calibration (data/maps/<id>.json) applied. */
  _listMaps() {
    const root = path.join(PUBLIC, 'maps');
    if (!fs.existsSync(root)) return [];
    const maps = [];
    for (const id of fs.readdirSync(root).sort()) {
      const file = path.join(root, id, 'map.json');
      if (!fs.existsSync(file)) continue;
      try {
        const map = JSON.parse(fs.readFileSync(file, 'utf8'));
        map.id = id;
        map.calibrated = false;
        const terrain = path.join(root, id, 'terrain.json');
        if (fs.existsSync(terrain)) {
          try {
            const t = JSON.parse(fs.readFileSync(terrain, 'utf8'));
            map.terrain3d = { cols: t.cols, rows: t.rows, spacingM: t.spacingM, objects: t.objects, generatedAt: t.generatedAt };
          } catch (err) { /* ignore a half-written export */ }
        }
        const override = path.join(this.config.dataDir, 'maps', `${id}.json`);
        if (fs.existsSync(override)) {
          const saved = JSON.parse(fs.readFileSync(override, 'utf8'));
          if (Array.isArray(saved.affine) && saved.affine.length === 6) {
            map.affine = saved.affine;
            map.calibrated = true;
            map.calibration = { points: (saved.points || []).length, rmsM: saved.rmsM, by: saved.by, at: saved.at };
          }
        }
        maps.push(map);
      } catch (err) {
        console.log(`[gateway] bad map ${id}: ${err.message}`);
      }
    }
    return maps;
  }

  _json(res, status, body) {
    res.writeHead(status, Object.assign({ 'Content-Type': 'application/json; charset=utf-8', 'Cache-Control': 'no-store' }, securityHeaders()));
    res.end(JSON.stringify(body));
  }

  // ---- browser WebSockets

  _sameOrigin(req) {
    const origin = req.headers.origin;
    if (!origin) return true;
    try {
      return new URL(origin).host === req.headers.host;
    } catch (_) {
      return false;
    }
  }

  _upgrade(req, socket, head) {
    const url = new URL(req.url, 'http://x');
    // The Unreal player page (/ps/) opens its WebSocket on this host with path "/": pass it on.
    if (url.pathname === '/') {
      if (!this._sameOrigin(req)) return rejectUpgrade(socket, 403, 'Forbidden');
      if (!this.auth.fromCookie(req.headers.cookie)) return rejectUpgrade(socket, 401, 'Unauthorized');
      return this.pixelStream.proxyUpgrade(req, socket, head);
    }
    if (url.pathname !== '/api') return rejectUpgrade(socket, 404, 'Not Found');

    // same-origin only (blocks other sites from using a logged-in browser)
    if (!this._sameOrigin(req)) return rejectUpgrade(socket, 403, 'Forbidden');

    const user = this.auth.fromCookie(req.headers.cookie);
    if (!user) return rejectUpgrade(socket, 401, 'Unauthorized');

    const ws = acceptUpgrade(req, socket);
    if (!ws) return;
    const client = { ws, user, ip: req.socket.remoteAddress, commands: [] };
    this.clients.add(client);
    console.log(`[gateway] ${user.name} (${user.role}) connected from ${client.ip}  - ${this.clients.size} browser(s)`);

    ws.on('message', (text) => this._fromBrowser(client, text));
    ws.on('close', () => {
      this.clients.delete(client);
      console.log(`[gateway] ${user.name} disconnected - ${this.clients.size} browser(s)`);
    });

    this._sendGatewayStatus(client);
    if (this.cache.ready) this._sendWelcome(client);
  }

  _fromBrowser(client, text) {
    let msg;
    try {
      msg = JSON.parse(text);
    } catch (_) {
      return this._send(client, 'error', { code: 'bad_json', message: 'message is not JSON' });
    }
    const type = String(msg.type || '');
    const id = msg.id;
    const body = msg.body && typeof msg.body === 'object' ? msg.body : {};

    // role changes / deletions take effect on the next command
    const current = this.auth.getUser(client.user.name);
    if (!current) {
      this._send(client, 'error', { code: 'unauthorized', message: 'user no longer exists' }, id);
      return client.ws.close(1008);
    }
    client.user = current;

    if (type === 'hello') {
      this._sendGatewayStatus(client, id);
      if (this.cache.ready) this._sendWelcome(client, id);
      return;
    }

    // simple flood guard: 30 commands per second per browser
    const now = Date.now();
    client.commands = client.commands.filter((t) => now - t < 1000);
    if (client.commands.length >= 30) return this._send(client, 'error', { code: 'rate_limited', message: 'too many commands' }, id);
    client.commands.push(now);

    if (!canRun(client.user.role, type)) {
      this._audit({ user: client.user.name, ip: client.ip, type, body, result: 'forbidden' });
      return this._send(client, 'error', { code: 'forbidden', message: `${type} is not allowed for role ${client.user.role}` }, id);
    }
    if (!this.upstreamReady) return this._send(client, 'error', { code: 'unavailable', message: 'generator not connected' }, id);

    const upstreamId = `g-${this.nextUpstreamId++}`;
    this.pending.set(upstreamId, { client, id, type, at: now });
    this._audit({ user: client.user.name, ip: client.ip, type, body });
    this._upstreamSend(type, body, upstreamId);
  }

  _send(client, type, body, id) {
    const envelope = { v: 1, type, ts: Date.now(), body };
    if (id !== undefined && id !== null) envelope.id = id;
    client.ws.send(JSON.stringify(envelope));
  }

  _sendGatewayStatus(client, id) {
    this._send(client, 'gateway', { generator: this.upstreamReady ? 'connected' : 'disconnected', user: client.user.name, role: client.user.role }, id);
  }

  _sendWelcome(client, id) {
    const c = this.cache;
    this._send(
      client,
      'welcome',
      {
        participantId: 'gateway',
        user: client.user.name,
        role: client.user.role,
        apiVersion: c.apiVersion,
        scenario: c.scenario,
        clock: c.clock,
        entities: c.entities,
        scenarios: c.scenarios,
      },
      id
    );
  }

  _broadcastRaw(text) {
    for (const c of this.clients) c.ws.send(text);
  }

  // ---- generator connection

  _connectUpstream() {
    if (this.stopping) return;
    const url = this.config.generator.url;
    let ws;
    try {
      ws = new WebSocket(url);
    } catch (err) {
      console.log(`[gateway] bad generator url ${url}: ${err.message}`);
      return;
    }
    this.upstream = ws;

    ws.onopen = () => {
      this.reconnectMs = 1000;
      ws.send(JSON.stringify({ v: 1, type: 'hello', id: 'g-hello', ts: Date.now(), body: { role: 'operator', token: this.config.generator.token, client: 'SimSpark gateway' } }));
    };
    ws.onmessage = (event) => this._fromGenerator(String(event.data));
    ws.onclose = () => {
      const wasReady = this.upstreamReady;
      this.upstreamReady = false;
      this.cache.ready = false;
      this.upstream = null;
      if (wasReady) {
        console.log('[gateway] generator disconnected');
        for (const c of this.clients) this._sendGatewayStatus(c);
      }
      for (const [upstreamId, p] of this.pending) {
        this._send(p.client, 'error', { code: 'unavailable', message: 'generator disconnected' }, p.id);
        this.pending.delete(upstreamId);
      }
      if (!this.stopping) setTimeout(() => this._connectUpstream(), this.reconnectMs);
      this.reconnectMs = Math.min(this.reconnectMs * 2, 10000);
    };
    ws.onerror = () => {}; // onclose follows
  }

  _upstreamSend(type, body, id) {
    if (this.upstream && this.upstream.readyState === WebSocket.OPEN) this.upstream.send(JSON.stringify({ v: 1, type, id, ts: Date.now(), body }));
  }

  _fromGenerator(text) {
    let msg;
    try {
      msg = JSON.parse(text);
    } catch (_) {
      return;
    }
    const body = msg.body || {};

    switch (msg.type) {
      case 'welcome':
        Object.assign(this.cache, {
          ready: true,
          apiVersion: body.apiVersion || 1,
          scenario: body.scenario,
          clock: body.clock,
          entities: body.entities || [],
          scenarios: body.scenarios || [],
        });
        if (!this.upstreamReady) console.log(`[gateway] generator connected (${this.config.generator.url}, ${this.cache.entities.length} entities)`);
        this.upstreamReady = true;
        for (const c of this.clients) {
          this._sendGatewayStatus(c);
          this._sendWelcome(c);
        }
        return;

      case 'state':
        this.cache.clock = body.clock;
        this.cache.entities = body.entities || [];
        return this._broadcastRaw(text);

      case 'scenario':
        this.cache.scenario = body;
        return this._broadcastRaw(text);

      case 'event':
        return this._broadcastRaw(text);

      case 'ack':
      case 'error': {
        if (msg.id === 'g-hello' && msg.type === 'error') {
          console.log(`[gateway] generator refused the gateway: ${body.message} (check generator.token)`);
          return;
        }
        if (msg.type === 'ack' && Array.isArray(body.scenarios)) this.cache.scenarios = body.scenarios;
        const p = this.pending.get(msg.id);
        if (!p) return;
        this.pending.delete(msg.id);
        if (msg.type === 'ack' && (p.type === 'scenario.save' || p.type === 'scenario.load')) this._refreshScenarioList();
        return this._send(p.client, msg.type, body, p.id);
      }

      default:
        return this._broadcastRaw(text);
    }
  }

  _refreshScenarioList() {
    const id = `g-${this.nextUpstreamId++}`;
    this.pending.set(id, { client: { ws: { send: () => {} }, user: {} }, id: null, type: 'scenario.list', at: Date.now(), internal: true });
    this._upstreamSend('scenario.list', {}, id);
  }

  _housekeeping() {
    const now = Date.now();
    for (const [upstreamId, p] of this.pending) {
      if (now - p.at > COMMAND_TIMEOUT_MS) {
        this.pending.delete(upstreamId);
        if (!p.internal) this._send(p.client, 'error', { code: 'timeout', message: `${p.type}: no reply from generator` }, p.id);
      }
    }
    // keep idle browser connections alive through proxies
    this.ticks = (this.ticks || 0) + 1;
    if (this.ticks % 20 === 0) for (const c of this.clients) c.ws.ping();
  }

  _audit(entry) {
    try {
      fs.appendFileSync(this.auditFile, JSON.stringify(Object.assign({ t: new Date().toISOString() }, entry)) + '\n');
    } catch (_) {}
  }
}

// ---------------------------------------------------------------------------
// helpers

function readJson(req) {
  return new Promise((resolve) => {
    let size = 0;
    const chunks = [];
    req.on('data', (c) => {
      size += c.length;
      if (size > 64 * 1024) req.destroy();
      else chunks.push(c);
    });
    req.on('end', () => {
      try {
        resolve(JSON.parse(Buffer.concat(chunks).toString('utf8') || '{}'));
      } catch (_) {
        resolve({});
      }
    });
  });
}

function contentType(file) {
  return (
    {
      '.html': 'text/html; charset=utf-8',
      '.js': 'text/javascript; charset=utf-8',
      '.css': 'text/css; charset=utf-8',
      '.json': 'application/json; charset=utf-8',
      '.png': 'image/png',
      '.svg': 'image/svg+xml',
      '.ico': 'image/x-icon',
      '.jpg': 'image/jpeg',
      '.bin': 'application/octet-stream',
      '.txt': 'text/plain; charset=utf-8',
    }[path.extname(file).toLowerCase()] || 'application/octet-stream'
  );
}

function securityHeaders() {
  return {
    'X-Content-Type-Options': 'nosniff',
    'X-Frame-Options': 'DENY',
    'Referrer-Policy': 'no-referrer',
    'Content-Security-Policy': "default-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; connect-src 'self' ws: wss:",
  };
}

// ---------------------------------------------------------------------------

if (require.main === module) {
  const config = loadConfig();
  const args = process.argv.slice(2);
  if (args.length) {
    runCli(config, args).catch((err) => {
      console.error(err.message);
      process.exitCode = 1;
    });
  } else {
    startLogFile(config);
    const gateway = new Gateway(config);
    gateway.start();
    // who is running: lets "Stop" in the Unreal panel (tools/stop.js) end a gateway started
    // anywhere (console window, background task, an earlier editor session)
    const controlFile = path.join(config.dataDir, 'control.json');
    try {
      fs.writeFileSync(controlFile, JSON.stringify({ pid: process.pid, port: config.listen.port, started: new Date().toISOString() }));
    } catch (_) {}
    process.on('exit', () => {
      try {
        if (JSON.parse(fs.readFileSync(controlFile, 'utf8')).pid === process.pid) fs.unlinkSync(controlFile);
      } catch (_) {}
    });
    const shutdown = () => (gateway.stop(), process.exit(0));
    watchOwnCode(gateway);
    process.on('SIGINT', shutdown);
    process.on('SIGTERM', shutdown);
    // an unexpected error ends the process with a failure code, so the Windows task restarts it
    process.on('uncaughtException', (err) => {
      console.log(`[gateway] FATAL ${err.stack || err}`);
      process.exit(1);
    });
  }
}

/**
 * The gateway's own code (server.js, lib/*.js) changed on disk, e.g. after an update: start a fresh
 * gateway from the new code and end this one, so nobody has to remember to restart it. Files under
 * public/ are read on every request and need no restart. Off with SIMSPARK_NO_RELOAD=1.
 */
function watchOwnCode(gateway) {
  if (process.env.SIMSPARK_NO_RELOAD === '1') return;
  const files = () => [__filename, ...fs.readdirSync(path.join(__dirname, 'lib')).filter((f) => f.endsWith('.js')).map((f) => path.join(__dirname, 'lib', f))];
  const stamp = () => {
    try {
      return files().map((f) => `${f}:${fs.statSync(f).mtimeMs}`).join('|');
    } catch (_) {
      return null;
    }
  };
  let known = stamp(), seen = known, restarting = false;
  const timer = setInterval(() => {
    const now = stamp();
    if (!now || restarting) return;
    if (now !== seen) return void (seen = now); // still being written: wait for it to settle
    if (now === known) return;
    restarting = true;
    console.log('[gateway] its code changed on disk - restarting with the new code');
    gateway.stop();
    setTimeout(() => {
      const { spawn } = require('child_process');
      spawn(process.execPath, [__filename], { cwd: process.cwd(), env: process.env, detached: true, stdio: 'ignore', windowsHide: true }).unref();
      process.exit(0);
    }, 800);
  }, 2000);
  timer.unref();
}

/** Copies console output, time-stamped, to config.logFile (default data/gateway.log), rotating at 5 MB. */
function startLogFile(config) {
  const file = path.resolve(config.dataDir, config.logFile || 'gateway.log');
  fs.mkdirSync(path.dirname(file), { recursive: true });
  const write = (line) => {
    try {
      if (fs.existsSync(file) && fs.statSync(file).size > 5 * 1024 * 1024) fs.renameSync(file, file + '.1');
      fs.appendFileSync(file, `${new Date().toISOString()} ${line}\n`);
    } catch (_) {}
  };
  for (const name of ['log', 'error']) {
    const original = console[name].bind(console);
    console[name] = (...args) => {
      original(...args);
      write(args.map((a) => (typeof a === 'string' ? a : JSON.stringify(a))).join(' '));
    };
  }
}

module.exports = { Gateway, loadConfig };
