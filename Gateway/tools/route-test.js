'use strict';
// Unsaved route marks in the selected-entity panel, against the mock generator (file-based baseline).
//   NODE_PATH=$(npm root -g) node tools/route-test.js
const fs = require('fs'), os = require('os'), path = require('path');
const gwDir = path.join(__dirname, '..');
const { Gateway } = require(gwDir + '/server');
const { startMockGenerator } = require(gwDir + '/tools/mock-generator');
const { chromium } = require('playwright');

(async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'gwrt-'));
  const gen = await startMockGenerator(17792, { token: 't' });
  const config = { file: path.join(dir, 'config.json'), listen: { host: '127.0.0.1', port: 18492 }, tls: {}, generator: { url: 'ws://127.0.0.1:17792/scenario', token: 't' }, dataDir: path.join(dir, 'data'), sessionHours: 1 };
  fs.mkdirSync(config.dataDir, { recursive: true });
  const gw = new Gateway(config);
  gw.auth.setUser('op', 'pw123456', 'operator');
  await gw.start();
  let fails = 0;
  const ok = (name, cond) => { console.log((cond ? 'PASS ' : 'FAIL ') + name); if (!cond) fails++; };
  const browser = await chromium.launch({ executablePath: '/usr/bin/google-chrome', args: ['--use-gl=swiftshader'] });
  const page = await browser.newPage({ viewport: { width: 1400, height: 900 } });
  page.on('pageerror', (e) => console.log('[pageerror]', e.message));
  await page.goto('http://127.0.0.1:18492/login.html');
  await page.fill('#name', 'op');
  await page.fill('input[type=password]', 'pw123456');
  await page.press('#password', 'Enter');
  await page.waitForTimeout(3000);
  const rows = () => page.$$eval('#route tbody tr', (trs) => trs.map((t) => ({ n: t.cells[0].textContent, changed: t.classList.contains('changed') })));
  const before = await rows();
  ok('route shown, nothing marked: ' + JSON.stringify(before), before.length >= 1 && before.every((r) => !r.changed));
  ok('save row hidden', await page.$eval('#routeSaveRow', (e) => e.hidden));
  const id = await page.evaluate(() => document.querySelector('#entities tr.sel, #entities tbody tr')?.dataset.id);
  // move point 2 the way Unreal's drag does (route.move -> new scenario message)
  const input = (await page.$$('#route tbody tr'))[0].$('input');
  const lat = await (await input).inputValue();
  await (await input).fill((parseFloat(lat) + 0.0005).toFixed(7));
  await (await input).dispatchEvent('change');
  await page.waitForTimeout(1500);
  const after = await rows();
  ok('only point 1 marked: ' + JSON.stringify(after), after[0].changed && after[0].n.includes('*') && after.filter((r) => r.changed).length === 1);
  ok('save row shown', !(await page.$eval('#routeSaveRow', (e) => e.hidden)));
  await page.click('#saveRoute');
  await page.waitForTimeout(1500);
  const saved = await rows();
  ok('after save nothing marked: ' + JSON.stringify(saved), saved.every((r) => !r.changed));
  ok('scenario.save sent', gen.received.some((m) => m.type === 'scenario.save'));
  // mobility (2.8): the profiles from the generator, and a change goes to it
  const opts = await page.$$eval('#mobility option', (o) => o.map((x) => x.value));
  ok('mobility profiles listed: ' + JSON.stringify(opts), opts.join() === 'road,offroad,foot');
  ok('current profile shown', (await page.$eval('#mobility', (e) => e.value)) === 'road');
  await page.selectOption('#mobility', 'foot');
  await page.waitForTimeout(600);
  ok('profile change sent', gen.received.some((m) => m.type === 'entity.setMotion' && m.body.mobility === 'foot'));
  ok('path status shown: ' + (await page.$eval('#pathStatus', (e) => e.textContent)), (await page.$eval('#pathStatus', (e) => e.textContent)).startsWith('foot'));
  // behaviour (6.1): a button per allowed order; point orders take the next map click
  const btns = await page.$$eval('#orderButtons button', (b) => b.map((x) => x.textContent));
  ok('order buttons: ' + JSON.stringify(btns), btns.length === 5);
  await page.click('#orderButtons button:nth-child(2)'); // hold
  await page.waitForTimeout(500);
  ok('hold ordered', gen.received.some((m) => m.type === 'entity.order' && m.body.kind === 'hold'));
  await page.click('#orderButtons button:nth-child(1)'); // moveTo -> click on the map
  await page.waitForTimeout(300);
  const box = await page.$eval('#map', (e) => { const r = e.getBoundingClientRect(); return { x: r.x + r.width / 2, y: r.y + r.height / 2 }; });
  await page.mouse.click(box.x + 40, box.y + 30);
  await page.waitForTimeout(600);
  const mv = gen.received.find((m) => m.type === 'entity.order' && m.body.kind === 'moveTo');
  ok('moveTo ordered at the clicked point: ' + JSON.stringify(mv && mv.body), !!mv && typeof mv.body.lat === 'number');
  ok('the click did not add a waypoint too', gen.received.filter((m) => m.type === 'route.add').length === 0);
  await page.click('#orderButtons button:last-child'); // cancel
  await page.waitForTimeout(400);
  ok('cancel sent', gen.received.some((m) => m.type === 'entity.cancelOrder'));
  await page.uncheck('#routineOn').catch(() => {});
  // start heading
  ok('start heading shown: ' + (await page.$eval('#startHeading', (e) => e.value)), (await page.$eval('#startHeading', (e) => e.value)) === '90');
  await page.click('#headRight');
  await page.waitForTimeout(500);
  const sp = gen.received.filter((m) => m.type === 'entity.setStartPose').pop();
  ok('heading +15 sent with the start position: ' + JSON.stringify(sp && sp.body), !!sp && sp.body.headingDeg === 105 && sp.body.lat === 32.5545);
  // add / remove entities (marked * until saved)
  const tpl = await page.$$eval('#addTemplate option', (o) => o.map((x) => x.value));
  ok('copy-of list: ' + JSON.stringify(tpl), tpl.includes('Car_01'));
  await page.click('#addEntity');
  await page.mouse.click(box.x - 60, box.y + 50);
  await page.waitForFunction(() => [...document.querySelectorAll('#entities tbody tr')].length > 1, null, { timeout: 5000 }).catch(() => {});
  await page.waitForTimeout(300);
  const add = gen.received.find((m) => m.type === 'entity.add');
  ok('entity.add sent at the clicked point: ' + JSON.stringify(add && add.body), !!add && add.body.copyOf === 'Car_01' && typeof add.body.lat === 'number' && !('headingDeg' in add.body));
  const rows1 = await page.$$eval('#entities tbody tr', (t) => t.map((r) => r.cells[0].textContent));
  ok('new entity marked *: ' + JSON.stringify(rows1), rows1.includes('Car_02 *'));
  ok('new entity selected', (await page.$eval('#entities tr.sel', (r) => r.dataset.id)) === 'Car_02');
  ok('unsaved note: ' + (await page.evaluate(() => document.getElementById('saveDirty').textContent)), (await page.evaluate(() => document.getElementById('saveDirty').textContent)).includes('1'));
  await page.evaluate(() => document.getElementById('save').click());
  await page.waitForFunction(() => ![...document.querySelectorAll('#entities tbody tr')].some((r) => r.cells[0].textContent.endsWith('*')), null, { timeout: 6000 }).catch(() => {});
  const rows2 = await page.$$eval('#entities tbody tr', (t) => t.map((r) => r.cells[0].textContent));
  ok('after save no *: ' + JSON.stringify(rows2), rows2.includes('Car_02') && !rows2.some((r) => r.endsWith('*')));
  ok('saved scenario becomes the startup one: ' + (await page.evaluate(() => document.getElementById('startupName').textContent)), (await page.evaluate(() => document.getElementById('startupName').textContent)) === 'scenario_01' && (await page.evaluate(() => document.getElementById('loadOnPlay').checked)));
  await page.evaluate(() => document.getElementById('loadOnPlay').click());
  await page.waitForTimeout(500);
  ok('load-on-Play off sent', gen.received.some((m) => m.type === 'scenario.setStartup' && m.body.loadOnPlay === false));
  await page.evaluate(() => { const b = document.getElementById('removeEntity'); b.click(); b.click(); });
  console.log('sent:', gen.received.slice(-4).map((m) => m.type).join(','));
  await page.waitForFunction(() => !!document.querySelector('#entities tr.removed'), null, { timeout: 6000 }).catch(() => {});
  const rows3 = await page.$$eval('#entities tbody tr', (t) => t.map((r) => r.className + ':' + r.cells[0].textContent));
  ok('removed (saved) entity shown struck with *: ' + JSON.stringify(rows3), rows3.some((r) => r.includes('removed') && r.includes('Car_02 *')));
  await page.screenshot({ path: '/tmp/route-test.png' });
  await browser.close();
  await gw.stop?.();
  gen.close?.();
  console.log(fails ? `${fails} FAILED` : 'route: all checks passed');
  process.exit(fails ? 1 : 0);
})();
