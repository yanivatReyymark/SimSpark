#!/usr/bin/env node
'use strict';
// End-to-end test of the gateway against the mock generator: login, roles, command
// forwarding, state fan-out, generator reconnect, HTTPS. Uses temporary ports and data.
//   node tools/selftest.js

const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { execFileSync } = require('child_process');
const { startMockGenerator } = require('./mock-generator');
const { Gateway } = require('../server');

const GEN_PORT = 17780;
const GW_PORT = 18443;

function makeConfig(dir, tls) {
  return {
    file: path.join(dir, 'config.json'),
    listen: { host: '127.0.0.1', port: GW_PORT },
    tls: tls || {},
    generator: { url: `ws://127.0.0.1:${GEN_PORT}/scenario`, token: 'secret-token' },
    dataDir: path.join(dir, 'data'),
    sessionHours: 1,
  };
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function waitFor(fn, what, ms = 3000) {
  const end = Date.now() + ms;
  while (Date.now() < end) {
    const v = fn();
    if (v) return v;
    await sleep(20);
  }
  throw new Error('timeout waiting for ' + what);
}

async function login(base, name, password) {
  const res = await fetch(base + '/api/login', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ name, password }) });
  return { status: res.status, cookie: (res.headers.get('set-cookie') || '').split(';')[0], body: await res.json() };
}

function openSocket(base, cookie, origin) {
  const url = base.replace(/^http/, 'ws') + '/api';
  const ws = new WebSocket(url, { headers: Object.assign({ Cookie: cookie }, origin ? { Origin: origin } : {}) });
  ws.messages = [];
  ws.onmessage = (e) => ws.messages.push(JSON.parse(e.data));
  return new Promise((resolve) => {
    ws.onopen = () => resolve(ws);
    ws.onerror = () => resolve(null);
  });
}

const last = (ws, pred) => [...ws.messages].reverse().find(pred);

async function run(tls) {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'simspark-gw-'));
  const config = makeConfig(dir, tls ? { cert: tls.cert, key: tls.key } : null);
  const base = `${tls ? 'https' : 'http'}://127.0.0.1:${GW_PORT}`;
  if (tls) process.env.NODE_TLS_REJECT_UNAUTHORIZED = '0'; // self-signed test certificate

  let gen = await startMockGenerator(GEN_PORT, { token: 'secret-token' });
  const gw = new Gateway(config);
  gw.auth.setUser('alice', 'operator-pass', 'operator');
  gw.auth.setUser('victor', 'viewer-pass', 'viewer');
  gw.auth.setUser('root', 'admin-pass1', 'admin');
  const log = console.log;
  console.log = () => {}; // keep the gateway quiet
  gw.start();
  try {
    await waitFor(() => gw.upstreamReady, 'generator connection');

    // -- with TLS, plain http on the same port redirects
    if (tls) {
      const plain = await fetch(`http://127.0.0.1:${GW_PORT}/x`, { redirect: 'manual' });
      assert.equal(plain.status, 301, 'http -> https redirect');
      assert.equal(plain.headers.get('location'), `https://127.0.0.1:${GW_PORT}/x`);
    }

    // -- health
    const health = await (await fetch(base + '/api/health')).json();
    assert.equal(health.ok, true);
    assert.equal(health.generator, true);

    // -- login
    assert.equal((await login(base, 'alice', 'wrong-pass')).status, 401, 'wrong password rejected');
    const alice = await login(base, 'alice', 'operator-pass');
    assert.equal(alice.status, 200);
    assert.equal(alice.body.role, 'operator');
    const victor = await login(base, 'victor', 'viewer-pass');
    assert.equal(victor.status, 200);

    // -- page needs a session
    const anon = await fetch(base + '/', { redirect: 'manual' });
    assert.equal(anon.status, 302, 'anonymous / redirects to login');
    const page = await fetch(base + '/', { headers: { Cookie: alice.cookie } });
    assert.equal(page.status, 200);
    assert.match(await page.text(), /SimSpark/);

    // -- websocket auth
    assert.equal(await openSocket(base, ''), null, 'no cookie: refused');
    assert.equal(await openSocket(base, alice.cookie, 'http://evil.example'), null, 'foreign origin: refused');
    const opWs = await openSocket(base, alice.cookie, base);
    const viewWs = await openSocket(base, victor.cookie, base);
    assert.ok(opWs && viewWs, 'sessions accepted');

    await waitFor(() => last(opWs, (m) => m.type === 'welcome'), 'welcome (operator)');
    const gwStatus = await waitFor(() => last(viewWs, (m) => m.type === 'gateway'), 'gateway status (viewer)');
    assert.equal(gwStatus.body.role, 'viewer');
    assert.equal(gwStatus.body.generator, 'connected');

    // -- state fan-out
    await waitFor(() => viewWs.messages.filter((m) => m.type === 'state').length >= 3, 'state stream');

    // -- roles
    viewWs.send(JSON.stringify({ type: 'clock.play', id: 'v1', body: {} }));
    const denied = await waitFor(() => last(viewWs, (m) => m.id === 'v1'), 'viewer reply');
    assert.equal(denied.type, 'error');
    assert.equal(denied.body.code, 'forbidden');
    assert.ok(!gen.received.some((m) => m.type === 'clock.play'), 'forbidden command not forwarded');

    viewWs.send(JSON.stringify({ type: 'scenario.list', id: 'v2', body: {} }));
    const list = await waitFor(() => last(viewWs, (m) => m.id === 'v2'), 'scenario.list reply');
    assert.equal(list.type, 'ack');
    assert.deepEqual(list.body.scenarios, ['a', 'b']);

    opWs.send(JSON.stringify({ type: 'clock.play', id: 'o1', body: {} }));
    const played = await waitFor(() => last(opWs, (m) => m.id === 'o1'), 'operator reply');
    assert.equal(played.type, 'ack', 'operator may play');
    await waitFor(() => last(viewWs, (m) => m.type === 'state' && m.body.clock.state === 'Running'), 'running state seen by viewer');

    // -- structural change reaches everyone
    opWs.send(JSON.stringify({ type: 'route.add', id: 'o2', body: { entityId: 'Car_01', lat: 32.556, lon: 35.034 } }));
    const doc = await waitFor(() => last(viewWs, (m) => m.type === 'scenario'), 'scenario broadcast');
    assert.equal(doc.body.entities[0].route.length, 2);

    // -- generator errors come back with the browser's id
    opWs.send(JSON.stringify({ type: 'route.move', id: 'o3', body: { entityId: 'Car_01', index: 9, lat: 1, lon: 1 } }));
    const err = await waitFor(() => last(opWs, (m) => m.id === 'o3'), 'error routed back');
    assert.equal(err.type, 'error');

    // -- admin endpoints
    assert.equal((await fetch(base + '/api/users', { headers: { Cookie: alice.cookie } })).status, 403, 'operator cannot list users');
    const root = await login(base, 'root', 'admin-pass1');
    const users = await (await fetch(base + '/api/users', { headers: { Cookie: root.cookie } })).json();
    assert.deepEqual(users.users.map((u) => u.name), ['alice', 'root', 'victor']);

    // -- maps: listed for users, imagery needs a session, calibration admin-only
    const mapsRes = await (await fetch(base + '/api/maps', { headers: { Cookie: victor.cookie } })).json();
    assert.ok(mapsRes.maps.length >= 1 && mapsRes.maps[0].affine.length === 6, 'map listed');
    const mapId = mapsRes.maps[0].id;
    assert.equal((await fetch(`${base}/maps/${mapId}/0/0_0.jpg`)).status, 401, 'tiles need a session');
    assert.equal((await fetch(`${base}/maps/${mapId}/0/0_0.jpg`, { headers: { Cookie: victor.cookie } })).status, 200, 'tile served');
    const affine = [0.07, 0, -100, 0, -0.07, 200];
    const post = (cookie) => fetch(`${base}/api/maps/${mapId}/georef`, { method: 'POST', headers: { Cookie: cookie, 'Content-Type': 'application/json' }, body: JSON.stringify({ affine, rmsM: 0.5 }) });
    assert.equal((await post(alice.cookie)).status, 403, 'operator cannot calibrate');
    const saved = await (await post(root.cookie)).json();
    const calibrated = saved.maps.find((m) => m.id === mapId);
    assert.ok(calibrated.calibrated && calibrated.affine[0] === 0.07, 'calibration applied');

    // -- demoted user loses the right at once
    gw.auth.setUser('alice', 'operator-pass', 'viewer');
    opWs.send(JSON.stringify({ type: 'clock.pause', id: 'o4', body: {} }));
    const demoted = await waitFor(() => last(opWs, (m) => m.id === 'o4'), 'demoted reply');
    assert.equal(demoted.body.code, 'forbidden');

    // -- generator restart: browsers told, gateway reconnects
    await gen.close();
    await waitFor(() => last(viewWs, (m) => m.type === 'gateway' && m.body.generator === 'disconnected'), 'disconnect notice');
    gen = await startMockGenerator(GEN_PORT, { token: 'secret-token' });
    await waitFor(() => gw.upstreamReady, 'reconnect', 8000);
    await waitFor(() => last(viewWs, (m) => m.type === 'gateway' && m.body.generator === 'connected'), 'reconnect notice');

    // -- audit trail
    const audit = fs.readFileSync(path.join(config.dataDir, 'audit.log'), 'utf8');
    assert.match(audit, /"type":"clock.play"/);
    assert.match(audit, /"result":"forbidden"/);

    opWs.close();
    viewWs.close();
  } finally {
    console.log = log;
    gw.stop();
    await gen.close();
    fs.rmSync(dir, { recursive: true, force: true });
  }
}

(async () => {
  await run(null);
  console.log('HTTP  : all checks passed');

  // HTTPS with a throwaway self-signed certificate (needs openssl on PATH)
  const certDir = fs.mkdtempSync(path.join(os.tmpdir(), 'simspark-cert-'));
  try {
    execFileSync('openssl', ['req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '1', '-subj', '/CN=127.0.0.1',
      '-keyout', path.join(certDir, 'k.pem'), '-out', path.join(certDir, 'c.pem')], { stdio: 'ignore' });
  } catch (_) {
    console.log('HTTPS : skipped (openssl not found)');
    return;
  }
  await sleep(300);
  await run({ cert: path.join(certDir, 'c.pem'), key: path.join(certDir, 'k.pem') });
  console.log('HTTPS : all checks passed');
  fs.rmSync(certDir, { recursive: true, force: true });
})().catch((err) => {
  console.error('FAILED:', err.stack);
  process.exit(1);
});
