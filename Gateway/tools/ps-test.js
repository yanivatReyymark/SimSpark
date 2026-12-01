// Browser test of the Unreal 3D view pass-through (step 3.7): a fake Pixel Streaming signalling
// server serves the player page and accepts its WebSocket; the page goes through the gateway.
//   NODE_PATH=$(npm root -g) node tools/ps-test.js <dir with Pixel Streaming www files>
const fs = require('fs'), os = require('os'), path = require('path'), http = require('http'), crypto = require('crypto');
const gwDir = path.join(__dirname, '..');
const { startMockGenerator } = require(gwDir + '/tools/mock-generator');
const { Gateway } = require(gwDir + '/server');
const { chromium } = require('playwright');
const www = process.argv[2];

(async () => {
  const seen = { pages: [], ws: [] };
  // fake signalling server: static files + WebSocket on the same port, CORS like Unreal's
  const fake = http.createServer((req, res) => {
    seen.pages.push(req.url);
    const f = path.join(www, decodeURIComponent(req.url.split('?')[0]).replace(/^\/+/, '') || 'player.html');
    if (!f.startsWith(www) || !fs.existsSync(f)) { res.writeHead(404); return res.end(); }
    const type = { '.html': 'text/html', '.js': 'application/javascript', '.css': 'text/css', '.png': 'image/png', '.ico': 'image/x-icon' }[path.extname(f)] || 'application/octet-stream';
    res.writeHead(200, { 'Content-Type': type });
    res.end(fs.readFileSync(f));
  });
  fake.on('upgrade', (req, socket) => {
    seen.ws.push({ url: req.url, origin: req.headers.origin, host: req.headers.host, cookie: !!req.headers.cookie });
    if (req.headers.origin !== 'http://127.0.0.1') { socket.end('HTTP/1.1 403 Forbidden\r\n\r\n'); return; }
    const accept = crypto.createHash('sha1').update(req.headers['sec-websocket-key'] + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64');
    socket.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${accept}\r\n\r\n`);
    const msg = Buffer.from(JSON.stringify({ type: 'config', peerConnectionOptions: { iceServers: [] } }));
    socket.write(Buffer.concat([Buffer.from([0x81, msg.length]), msg]));
    socket.on('data', (d) => {
      if ((d[0] & 0x0f) !== 1) return;
      const len = d[1] & 0x7f, mask = d.slice(2, 6), body = Buffer.from(d.slice(6, 6 + len).map((b, i) => b ^ mask[i % 4]));
      seen.ws.push({ fromPlayer: body.toString() });
    });
  });
  await new Promise((r) => fake.listen(18081, '127.0.0.1', r));

  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'gwps-'));
  const gen = await startMockGenerator(17791, { token: 't' });
  const config = { file: path.join(dir, 'config.json'), listen: { host: '127.0.0.1', port: 18491 }, tls: {}, generator: { url: 'ws://127.0.0.1:17791/scenario', token: 't' }, dataDir: path.join(dir, 'data'), sessionHours: 1, pixelStreaming: { url: 'http://127.0.0.1:18081', page: 'uiless.html' } };
  fs.mkdirSync(config.dataDir, { recursive: true });
  const gw = new Gateway(config);
  gw.auth.setUser('op', 'pw123456', 'operator');
  await gw.start();
  const ok = (name, cond) => console.log((cond ? 'PASS ' : 'FAIL ') + name);

  const browser = await chromium.launch({ executablePath: '/usr/bin/google-chrome', args: ['--use-gl=swiftshader', '--enable-webgl', '--ignore-gpu-blocklist', '--autoplay-policy=no-user-gesture-required'] });
  const page = await browser.newPage({ viewport: { width: 1400, height: 800 } });
  page.on('pageerror', (e) => console.log('[pageerror]', e.message));
  // not logged in: no page
  const anon = await page.goto('http://127.0.0.1:18491/ps/uiless.html');
  ok('anonymous /ps/ refused', anon.status() === 401);
  await page.goto('http://127.0.0.1:18491/login.html');
  await page.fill('#name', 'op');
  await page.fill('input[type=password]', 'pw123456');
  await page.press('#password', 'Enter');
  await page.waitForTimeout(2500);
  const st = await page.evaluate(() => fetch('/api/ps/status').then((r) => r.json()));
  ok('status available: ' + JSON.stringify(st), st.available === true);
  if (!(await page.evaluate(() => document.body.classList.contains('in3d')))) await page.click('#view3dBtn');
  await page.waitForTimeout(1500);
  ok('source selector visible in 3D', await page.isVisible('#src3d'));
  await page.selectOption('#src3d', 'unreal');
  await page.waitForTimeout(4000);
  ok('frame shown', await page.isVisible('#viewUe iframe'));
  ok('player page served by the gateway, not fetched from Unreal: [' + seen.pages.join(',') + ']', !seen.pages.some((p) => p.startsWith('/uiless')) && (await page.frames().length) > 1);
  const ws = seen.ws.find((w) => w.url);
  ok('player websocket reached Unreal side: ' + JSON.stringify(ws), ws && ws.url === '/' && ws.origin === 'http://127.0.0.1' && !ws.cookie);
  ok('player spoke through the pipe: ' + JSON.stringify(seen.ws.filter((w) => w.fromPlayer).map((w) => w.fromPlayer)), seen.ws.some((w) => w.fromPlayer && /listStreamers|subscribe/.test(w.fromPlayer)));
  const sm = () => gen.received.filter((m) => m.type === 'view.streamMode').map((m) => m.body.on);
  ok('Unreal told to hide its panel: ' + JSON.stringify(sm()), sm()[sm().length - 1] === true);
  await page.waitForTimeout(600);
  const lbl = await page.$$eval('#viewUeLabels span', (ss) => ss.map((x) => x.textContent));
  ok('names drawn over the Unreal picture: ' + JSON.stringify(lbl), lbl.includes('Car_01'));
  const ed = () => gen.received.filter((m) => m.type === 'view.edit').map((m) => m.body);
  ok('Unreal told the selection: ' + JSON.stringify(ed()), ed().length && ed()[ed().length - 1].entityId === 'Car_01' && ed()[ed().length - 1].addPoints === false);
  await page.click('#modeAdd');
  await page.waitForTimeout(400);
  ok('add points turned on in Unreal: ' + JSON.stringify(ed()), ed()[ed().length - 1].addPoints === true);
  await page.click('#modeAdd');
  await page.waitForTimeout(400);
  ok('add points turned off in Unreal', ed()[ed().length - 1].addPoints === false);
  const kb = () => gen.received.filter((m) => m.type === 'view.keyboard').length;
  const kb0 = kb();
  await page.mouse.click(700, 400);
  await page.waitForTimeout(500);
  ok('a click in the picture asks Unreal for the keyboard', kb() > kb0);
  await page.screenshot({ path: '/tmp/ps-unreal.png' });
  await page.selectOption('#src3d', 'webgl');
  await page.waitForTimeout(800);
  ok('back to WebGL removes the frame', !(await page.$('#viewUe iframe')) && await page.isVisible('#view3d'));
  ok('Unreal told to show its panel again: ' + JSON.stringify(sm()), sm()[sm().length - 1] === false);
  // stream off: message instead of frame
  fake.close();
  for (const s of [fake]) s.closeAllConnections && s.closeAllConnections();
  await page.selectOption('#src3d', 'unreal');
  await page.waitForTimeout(1500);
  ok('stream off -> message: ' + (await page.textContent('#viewUeMsg')), (await page.isVisible('#viewUeMsg')) && !(await page.$('#viewUe iframe')));
  await page.screenshot({ path: '/tmp/ps-off.png' });
  await browser.close();
  gw.stop();
  gen.close && gen.close();
  process.exit(0);
})().catch((e) => { console.error(e); process.exit(1); });
