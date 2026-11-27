// Stops the running gateway, wherever it was started (console window, background task, the Unreal
// panel in an earlier editor session). The gateway writes its process id to data/control.json.
//   node tools/stop.js
'use strict';
const fs = require('fs');
const net = require('net');
const path = require('path');

const dataDir = path.join(__dirname, '..', 'data');
const file = path.join(dataDir, 'control.json');

function portBusy(port) {
  return new Promise((resolve) => {
    const s = net.connect({ host: '127.0.0.1', port });
    s.setTimeout(500, () => (s.destroy(), resolve(false)));
    s.once('connect', () => (s.destroy(), resolve(true)));
    s.once('error', () => resolve(false));
  });
}

(async () => {
  let info;
  try {
    info = JSON.parse(fs.readFileSync(file, 'utf8'));
  } catch (_) {
    console.log('no running gateway recorded (data/control.json); a gateway older than this tool must be closed by hand');
    process.exit(1);
  }
  try {
    process.kill(info.pid);
  } catch (e) {
    console.log(`gateway process ${info.pid} not found (${e.code}); clearing the record`);
    try { fs.unlinkSync(file); } catch (_) {}
    process.exit(0);
  }
  for (let i = 0; i < 20 && (await portBusy(info.port)); i++) await new Promise((r) => setTimeout(r, 250));
  try { fs.unlinkSync(file); } catch (_) {}
  console.log(`gateway ${info.pid} stopped`);
})();
