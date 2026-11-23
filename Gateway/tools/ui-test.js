// Browser test of the web UI panel system (step 5.2): runs the gateway against the mock generator in
// headless Chrome (playwright) and checks every panel transition and the saved layouts.
//   NODE_PATH=$(npm root -g) node tools/ui-test.js      (needs playwright and Chrome; not needed to run SimSpark)
// Screenshots go to /tmp/t3d/.
const fs = require('fs'), os = require('os'), path = require('path');
const gwDir = '/home/claude/simspark/Gateway';
const { startMockGenerator } = require(gwDir + '/tools/mock-generator');
const { Gateway } = require(gwDir + '/server');
const auth = require(gwDir + '/lib/auth');
const { chromium } = require('playwright');
(async () => {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'gw3d-'));
  const gen = await startMockGenerator(17790, { token: 't' });
  const config = { file: path.join(dir,'config.json'), listen:{host:'127.0.0.1',port:18490}, tls:{}, generator:{url:'ws://127.0.0.1:17790/scenario',token:'t'}, dataDir:path.join(dir,'data'), sessionHours:1 };
  fs.mkdirSync(config.dataDir, {recursive:true});
  const gw = new Gateway(config);
  gw.auth.setUser('op','pw123456','operator');
  await gw.start();
  const browser = await chromium.launch({ executablePath: '/usr/bin/google-chrome', args: ['--use-gl=swiftshader','--enable-webgl','--ignore-gpu-blocklist'] });
  const page = await browser.newPage({ viewport: { width: 1672, height: 941 } });
  page.on('console', (m) => console.log('[page]', m.text()));
  page.on('pageerror', (e) => console.log('[pageerror]', e.message));
  await page.goto('http://127.0.0.1:18490/login.html');
  await page.fill('#name', 'op');
  await page.fill('input[type=password]', 'pw123456');
  await page.press('#password', 'Enter');
  await page.waitForTimeout(1500);
  await page.screenshot({ path: '/tmp/t3d/2d.png' });
  await page.waitForTimeout(3500);
  const st = async (id) => page.evaluate((id) => { const el = document.querySelector(`[data-panel=${id}]`); const r = el.getBoundingClientRect(); return `${el.dataset.mode}/${el.dataset.placement}/${el.dataset.edge} ${Math.round(r.left)},${Math.round(r.top)} ${Math.round(r.width)}x${Math.round(r.height)} hidden=${el.hidden}`; }, id);
  const ok = (name, cond) => console.log((cond ? 'PASS ' : 'FAIL ') + name);
  console.log('start ws:', await st('selected'), '| ent:', await st('entities'));
  await page.screenshot({ path: '/tmp/t3d/p0.png' });
  const head = (id) => page.locator(`[data-panel=${id}] .panel-head`);
  await page.click('[data-panel=entities] .p-collapse'); await page.waitForTimeout(300);
  ok('collapse', (await st('entities')).startsWith('collapsed/docked'));
  await page.locator('[data-panel=entities] .panel-title').click(); await page.waitForTimeout(300);
  ok('handle -> peek', (await st('entities')).startsWith('peek/docked'));
  const peek = await page.locator('[data-panel=entities] .panel-peek').innerText();
  ok('peek shows selection: ' + peek.replace(/\n/g,' | '), /Car_01/.test(peek));
  await page.click('[data-panel=entities] .p-expand'); await page.waitForTimeout(300);
  ok('peek -> full', (await st('entities')).startsWith('full/docked'));
  // drag inward -> floating
  const hb = await page.locator('[data-panel=entities] .panel-title').boundingBox();
  await page.mouse.move(hb.x + hb.width / 2, hb.y + hb.height / 2); await page.mouse.down();
  await page.mouse.move(hb.x + 150, hb.y + 120, { steps: 8 }); await page.mouse.move(hb.x + 400, hb.y + 200, { steps: 8 }); await page.mouse.up();
  await page.waitForTimeout(300);
  ok('drag inward -> floating: ' + await st('entities'), (await st('entities')).startsWith('full/floating'));
  // resize from the se corner
  const pb = await page.locator('[data-panel=entities]').boundingBox();
  console.log('panel info:', await page.evaluate(() => { const el = document.querySelector('[data-panel=entities]'); const cs = getComputedStyle(el); const r = el.getBoundingClientRect(); const c = document.elementFromPoint(r.left + r.width/2, r.top + 20); return [cs.display, cs.visibility, cs.zIndex, cs.pointerEvents, cs.position, el.style.cssText, c && (c.className+' '+c.tagName)].join(' | '); }));
  console.log('at corner:', await page.evaluate(([x,y]) => { const e = document.elementFromPoint(x,y); return e.className + ' ' + e.tagName; }, [pb.x + pb.width - 4, pb.y + pb.height - 4]));
  await page.mouse.move(pb.x + pb.width - 4, pb.y + pb.height - 4); await page.mouse.down();
  await page.mouse.move(pb.x + pb.width + 80, pb.y + pb.height + 60, { steps: 6 }); await page.mouse.up();
  const pb2 = await page.locator('[data-panel=entities]').boundingBox();
  ok(`resize ${Math.round(pb.width)}x${Math.round(pb.height)} -> ${Math.round(pb2.width)}x${Math.round(pb2.height)}`, pb2.width > pb.width + 50 && pb2.height > pb.height + 40);
  await page.screenshot({ path: '/tmp/t3d/p1-floating.png' });
  // drag to the bottom edge -> docked bottom (with preview)
  const hb2 = await page.locator('[data-panel=entities] .panel-title').boundingBox();
  await page.mouse.move(hb2.x + hb2.width / 2, hb2.y + hb2.height / 2); await page.mouse.down();
  const vp = page.viewportSize();
  await page.mouse.move(vp.width * 0.25, vp.height - 30, { steps: 10 });
  const pv = await page.evaluate(() => !document.querySelector('.dock-preview').hidden);
  ok('dock preview shown near the edge', pv);
  await page.screenshot({ path: '/tmp/t3d/p2-preview.png' });
  await page.mouse.up(); await page.waitForTimeout(400);
  ok('drop in zone -> docked bottom: ' + await st('entities'), (await st('entities')).startsWith('full/docked/bottom'));
  await page.screenshot({ path: '/tmp/t3d/p3-bottom.png' });
  // undock / dock buttons
  await page.click('[data-panel=entities] .p-float'); await page.waitForTimeout(300);
  ok('undock button -> floating', (await st('entities')).startsWith('full/floating'));
  await page.click('[data-panel=entities] .p-dock'); await page.waitForTimeout(300);
  ok('dock button -> docked', (await st('entities')).startsWith('full/docked'));
  // floating collapse
  await page.click('[data-panel=entities] .p-float'); await page.waitForTimeout(200);
  await page.click('[data-panel=entities] .p-collapse'); await page.waitForTimeout(200);
  ok('floating collapse', (await st('entities')).startsWith('collapsed/floating'));
  // workspace hides it, state kept
  await page.click('button[data-ws=settings]'); await page.waitForTimeout(300);
  ok('hidden in settings ws', (await st('entities')).includes('hidden=true'));
  // layouts
  await page.fill('#layoutName', 'test1'); await page.click('#layoutSaveAs'); await page.waitForTimeout(500);
  console.log('layout msg:', await page.locator('#layoutMsg').innerText());
  await page.click('#layoutDefault'); await page.waitForTimeout(500);
  await page.click('button[data-ws=entities]'); await page.waitForTimeout(300);
  ok('default restored: ' + await st('entities'), (await st('entities')).startsWith('full/docked/left'));
  await page.click('button[data-ws=settings]'); await page.waitForTimeout(200);
  await page.selectOption('#layoutSel', 'test1'); await page.click('#layoutLoad'); await page.waitForTimeout(500);
  ok('load test1: ' + await st('entities') + ' ws=' + await page.evaluate(() => Shell.ws), (await st('entities')).startsWith('collapsed/floating') && (await page.evaluate(() => Shell.ws)) === 'settings');
  await page.click('button[data-ws=run]'); await page.waitForTimeout(1800);
  await page.reload(); await page.waitForTimeout(3500);
  ok('after reload (last): ' + await st('entities') + ' ws=' + await page.evaluate(() => Shell.ws), (await page.evaluate(() => Shell.ws)) === 'run' && (await st('entities')).startsWith('collapsed/floating'));
  await page.screenshot({ path: '/tmp/t3d/p4-reload.png' });
  await browser.close(); gw.stop && gw.stop(); gen.close && gen.close(); process.exit(0);
})().catch((e) => { console.error(e); process.exit(1); });
