"use strict";
// Scenario control page served by the gateway: map + panels. Talks to wss://<host>/api.

const $ = (id) => document.getElementById(id);
const ROLES = ["viewer", "uut-operator", "operator", "admin"];
let ws = null, nextId = 1, selected = null, scenario = null, entities = {}, retryMs = 1000;
let me = { user: "", role: "viewer" };
let maps = [], currentMap = null;
const pending = new Map(); // command id -> type

const canOperate = () => ROLES.indexOf(me.role) >= ROLES.indexOf("operator");

// ---------------------------------------------------------------------------
// map

const mapView = new SimSparkMap.MapView($("map"), {
  canEdit: canOperate,
  onSelect: (id) => select(id),
  onAddPoint: (lat, lon) => mapPoint(lat, lon),
  onMovePoint: (id, index, lat, lon) => send("route.move", { entityId: id, index, lat, lon }),
  onWaypointMenu: (id, index, point) => waypointMenu(id, index, point),
  onCursor: (g) => ($("cursor").textContent = `${g.lat.toFixed(7)}, ${g.lon.toFixed(7)}`),
  onFollowChange: (on) => ($("follow").checked = on),
  onCalibrateClick: (pixel) => calibrateClick(pixel),
  onCalibrationChange: (points, fit) => calibrationInfo(points, fit),
  // a click on empty map while the 3D view is the main one (the map is then the minimap): look there
  onEmptyClick: (g) => { if (in3d && view3d) view3d.focusOn(g.lat, g.lon, (view3d.target() || {}).dist || 150); },
});

// ---------------------------------------------------------------------------
// 3D view (loaded on first use; three.js is in vendor/)

let view3d = null, in3d = false, startedIn3d = false;
const views = (fn) => { fn(mapView); if (view3d) fn(view3d); };

async function toggle3D(on = !in3d) {
  if (on && !view3d) {
    try {
      const mod = await import("./view3d.js");
      view3d = new mod.View3D($("view3d"), {
        canEdit: canOperate,
        onSelect: (id) => select(id),
        onAddPoint: (lat, lon) => mapPoint(lat, lon),
        onMovePoint: (id, index, lat, lon) => send("route.move", { entityId: id, index, lat, lon }),
        onWaypointMenu: (id, index, point) => waypointMenu(id, index, point),
        onCursor: (g) => ($("cursor").textContent = `${g.lat.toFixed(7)}, ${g.lon.toFixed(7)}`),
        onCamera: (m) => mapView.setViewMarker(in3d ? m : null),
      });
      await view3d.setMap(currentMap);
      view3d.setScenario(scenario);
      view3d.setState(Object.values(entities));
      view3d.setSelected(selected);
      view3d.setMode(mapView.mode === "add" ? "add" : "pan");
    } catch (err) {
      return log("err", `3D view failed: ${err.message}`);
    }
  }
  if (on === in3d) return;
  in3d = on;
  document.body.classList.toggle("in3d", on);
  $("view3dBtn").classList.toggle("on", on);
  $("view3dBtn").textContent = on ? "2D" : "3D";
  if (on) {
    // look at what the 2D map shows
    const c = mapView.pixelToGeo ? mapView.pixelToGeo(mapView.view.cx, mapView.view.cy) : null;
    if (c) {
      const mPerPx = Math.hypot(mapView.affine[0], mapView.affine[3]);
      const across = Math.min(mapView.w, mapView.h) / mapView.view.scale * mPerPx; // metres visible
      view3d.focusOn(c.lat, c.lon, Math.max(40, Math.min(1500, across * 0.9)));
    }
  } else {
    const t = view3d.target();
    if (t) mapView.centerOn(t.lat, t.lon, Math.max(40, Math.min(1500, t.dist * 1.1)));
  }
  apply3dSource();
  window.dispatchEvent(new CustomEvent("simspark:viewmode", { detail: { in3d: on } }));
}

// ---------------------------------------------------------------------------
// Second 3D source (step 3.7): the picture Unreal renders, streamed with Pixel Streaming.
// The gateway serves Unreal's player page under /ps/ and passes its WebSocket through.

let src3d = "webgl";
try { if (localStorage.getItem("simspark.src3d") === "unreal") src3d = "unreal"; } catch (e) { /* storage off */ }
$("src3d").value = src3d;
$("src3d").onchange = () => {
  src3d = $("src3d").value;
  try { localStorage.setItem("simspark.src3d", src3d); } catch (e) { /* storage off */ }
  apply3dSource();
};

// Unreal hides its own panel and on-screen messages while the web shows its picture.
let ueStreamMode = false;
function setUeStreamMode(on) {
  if (on === ueStreamMode || !ws || ws.readyState !== WebSocket.OPEN) return;
  ueStreamMode = on;
  send("view.streamMode", { on });
}
window.addEventListener("beforeunload", () => setUeStreamMode(false));

// Clicks in the Unreal picture go to Unreal itself: tell it the selected entity and whether
// "add points" is on, so a click on the terrain there adds a point to that entity's route.
let ueEditSent = "";
function sendUeEdit() {
  const on = in3d && src3d === "unreal";
  const body = { entityId: selected || "", addPoints: on && mapView.mode === "add" };
  const key = on ? JSON.stringify(body) : "";
  if (key === ueEditSent || !ws || ws.readyState !== WebSocket.OPEN || !canOperate()) return;
  if (!on && !ueEditSent) return;
  ueEditSent = key;
  send("view.edit", on ? body : { entityId: selected || "", addPoints: false });
}

// "view" from Unreal (while streaming): its camera and footprint for the minimap, and the names'
// positions on its picture, drawn here over the video.
function applyUeView(v) {
  if (!(in3d && src3d === "unreal")) return;
  mapView.setViewMarker(v.cam && v.footprint ? { cam: v.cam, footprint: v.footprint } : null);
  const box = $("viewUeLabels");
  const frame = $("viewUe").querySelector("iframe");
  let area = $("viewUe").getBoundingClientRect();
  const outer = area;
  try {
    // the player keeps the picture's aspect inside the frame: place the names on the video itself
    const video = frame && frame.contentDocument && frame.contentDocument.querySelector("video");
    if (video) {
      const r = video.getBoundingClientRect(), f = frame.getBoundingClientRect();
      const vw = video.videoWidth || v.viewW, vh = video.videoHeight || v.viewH;
      const s = Math.min(r.width / vw, r.height / vh);
      area = { left: f.left + r.left + (r.width - vw * s) / 2, top: f.top + r.top + (r.height - vh * s) / 2, width: vw * s, height: vh * s };
    }
  } catch (e) { /* frame not ready */ }
  const spans = [];
  for (const l of v.labels || []) {
    const e = entities[l.id] || {};
    const span = document.createElement("span");
    span.textContent = e.foreign ? `${l.id} (${e.ownerId || "foreign"})` : l.id;
    span.className = l.id === selected ? "sel" : e.foreign ? "foreign" : "";
    span.style.left = `${area.left - outer.left + l.x * area.width}px`;
    span.style.top = `${area.top - outer.top + l.y * area.height - 2}px`;
    spans.push(span);
  }
  box.replaceChildren(...spans);
}

async function apply3dSource() {
  const ue = in3d && src3d === "unreal";
  setUeStreamMode(ue);
  sendUeEdit();
  if (!ue) $("viewUeLabels").replaceChildren();
  if (view3d) view3d.show(in3d && !ue);
  document.body.classList.toggle("in3d-ue", ue);
  $("viewUe").hidden = !ue;
  const frame = $("viewUe").querySelector("iframe");
  if (!ue) {
    if (frame) frame.remove(); // leaving: stop receiving the video
    return;
  }
  mapView.setViewMarker(null);
  if (frame) return;
  const msg = $("viewUeMsg");
  msg.onclick = () => apply3dSource(); // try again
  msg.textContent = I18N.t("ue.connecting", "Connecting to Unreal...");
  msg.hidden = false;
  let st = null;
  try {
    const r = await fetch("/api/ps/status");
    if (r.ok) st = await r.json();
  } catch (e) { /* gateway down */ }
  if (!(in3d && src3d === "unreal") || $("viewUe").querySelector("iframe")) return; // changed meanwhile
  if (!st || !st.available) {
    msg.textContent = I18N.t("ue.off", "The Unreal stream is not running.");
    return;
  }
  msg.hidden = true;
  const f = document.createElement("iframe");
  f.src = st.page;
  f.title = "Unreal";
  f.allow = "autoplay; fullscreen";
  $("viewUe").appendChild(f);
  f.focus();
  watchUeKeyboard(f);
}

// Keep WASD working in the Unreal picture: the keyboard must be in the player frame here, and in the
// Play viewport there. Clicking the picture (or moving into it) puts it in the frame; a click there
// also asks Unreal to take the keyboard back if something else grabbed it, and to let go of keys
// whose release got lost (the camera otherwise stops or keeps drifting).
let ueKeyboardAt = 0;
function ueKeyboard(releaseKeys) {
  if (!releaseKeys) {
    const now = Date.now();
    if (now - ueKeyboardAt < 1500) return;
    ueKeyboardAt = now;
  }
  send("view.keyboard", releaseKeys ? { releaseKeys: true } : {});
}
function watchUeKeyboard(f) {
  const editing = () => {
    const t = document.activeElement;
    return t && t !== f && (t.tagName === "INPUT" || t.tagName === "SELECT" || t.tagName === "TEXTAREA");
  };
  $("viewUe").onmouseenter = () => {
    if (!editing()) f.focus();
  };
  f.addEventListener("load", () => {
    try {
      const w = f.contentWindow;
      w.addEventListener("pointerdown", () => ueKeyboard(false), true);
      // keys held while the keyboard left the picture never got their key-up in Unreal
      w.addEventListener("blur", () => ueKeyboard(true));
    } catch (e) { /* not reachable */ }
  });
}
$("view3dBtn").onclick = () => toggle3D();
window.addEventListener("keydown", (ev) => {
  const t = document.activeElement;
  if (t && (t.tagName === "INPUT" || t.tagName === "SELECT" || t.tagName === "TEXTAREA")) return;
  if (ev.code === "KeyV" && !ev.ctrlKey && !ev.metaKey) toggle3D();
});

async function loadMaps() {
  const res = await fetch("/api/maps");
  if (!res.ok) return;
  maps = (await res.json()).maps || [];
  const sel = $("mapSel");
  sel.innerHTML = "";
  for (const m of maps) sel.add(new Option(m.name + (m.calibrated ? "" : " (uncalibrated)"), m.id));
  if (!maps.length) return log("err", "no maps installed (Gateway/public/maps)");
  const keep = currentMap && maps.find((m) => m.id === currentMap.id);
  useMap(keep || maps[0]);
  if (!startedIn3d && currentMap.terrain3d) { startedIn3d = true; toggle3D(true); }
}

function useMap(m) {
  currentMap = m;
  $("mapSel").value = m.id;
  mapView.setMap(m);
  mapView.setScenario(scenario);
  mapView.setState(Object.values(entities));
  mapView.setSelected(selected);
  if (view3d) view3d.setMap(m);
}

$("mapSel").onchange = (e) => useMap(maps.find((m) => m.id === e.target.value));
$("fit").onclick = () => (in3d && view3d ? view3d.fit() : mapView.fit());
$("follow").onchange = (e) => mapView.setFollow(e.target.checked);

// A click on the map in "add" mode: a waypoint, or the point of an order waiting for one (moveTo)
let pendingOrder = null;
let pendingAdd = null; // id of the entity to copy, waiting for a click on the map
function mapPoint(lat, lon) {
  if (pendingAdd) {
    send("entity.add", { copyOf: pendingAdd, lat, lon }); // facing like the entity it copies
    pendingAdd = null;
    setMode("pan");
    $("addEntity").classList.remove("on");
    return;
  }
  if (!selected) return log("err", "select an entity first");
  if (pendingOrder) {
    send("entity.order", { entityId: selected, kind: pendingOrder, lat, lon });
    pendingOrder = null;
    setMode("pan");
    renderOrders(true);
    return;
  }
  send("route.add", { entityId: selected, lat, lon });
}

function setMode(mode) {
  if (mode !== "add" && pendingOrder) { pendingOrder = null; renderOrders(true); }
  if (mode !== "add" && pendingAdd) { pendingAdd = null; $("addEntity").classList.remove("on"); }
  mapView.setMode(mode);
  if (view3d) view3d.setMode(mode);
  sendUeEdit();
  $("modePan").classList.toggle("on", mode === "pan");
  $("modeAdd").classList.toggle("on", mode === "add");
  $("calibPick").classList.toggle("on", mode === "calibrate");
}
$("modePan").onclick = () => { setMode("pan"); pickSnapshot = null; calibHint(null); };
$("modeAdd").onclick = () => setMode(mapView.mode === "add" ? "pan" : "add");
document.addEventListener("keydown", (e) => {
  if (e.key === "Escape") { setMode("pan"); hideMenu(); pickSnapshot = null; calibHint(null); }
});

// ---- waypoint context menu

function waypointMenu(id, index, point) {
  if (window.WaypointEditor) return WaypointEditor.open(id, index, point, lastMouse); // new interface
  const menu = $("menu");
  menu.innerHTML = "";
  const title = document.createElement("div");
  title.className = "title";
  title.textContent = `${id} - waypoint ${index + 1}`;
  menu.appendChild(title);
  const item = (text, fn) => {
    const b = document.createElement("button");
    b.textContent = text;
    b.onclick = () => { hideMenu(); fn(); };
    menu.appendChild(b);
  };
  item("Edit coordinates...", () => {
    const text = prompt(`Waypoint ${index + 1} of ${id}: "lat, lon"`, `${point.lat.toFixed(7)}, ${point.lon.toFixed(7)}`);
    if (!text) return;
    const [lat, lon] = text.split(",").map((v) => parseFloat(v));
    if (!Number.isFinite(lat) || !Number.isFinite(lon)) return log("err", "expected: lat, lon");
    send("route.move", { entityId: id, index, lat, lon });
  });
  item("Insert point before", () => {
    const route = (scenario.entities.find((x) => x.id === id) || {}).route || [];
    const prev = route[index - 1] || point;
    send("route.add", { entityId: id, index, lat: (prev.lat + point.lat) / 2, lon: (prev.lon + point.lon) / 2 });
  });
  item("Delete point", () => send("route.remove", { entityId: id, index }));
  const r = $("map").getBoundingClientRect();
  menu.hidden = false;
  menu.style.left = Math.min(lastMouse.x, r.right - 180) + "px";
  menu.style.top = lastMouse.y + "px";
}
const lastMouse = { x: 0, y: 0 };
document.addEventListener("pointermove", (e) => { lastMouse.x = e.clientX; lastMouse.y = e.clientY; });
document.addEventListener("pointerdown", (e) => { if (!$("menu").contains(e.target)) hideMenu(); });
function hideMenu() { $("menu").hidden = true; }

// ---- calibration (admin)
//
// Each point pairs where an entity REALLY is (its lat/lon from the generator, taken when Pick is
// pressed) with the spot clicked on the photo. 3+ points are required to save, so a bad click
// shows up as a large residual instead of silently bending the map.

let pickSnapshot = null;

function calibHint(text) {
  $("calibHint").textContent = text || "";
  $("calibHint").hidden = !text;
}

$("calibPick").onclick = () => {
  if (mapView.mode === "calibrate") {
    pickSnapshot = null;
    calibHint(null);
    return setMode("pan");
  }
  const e = entities[selected];
  if (!e) return log("err", "select an entity first");
  const here = mapView.frame.toEN(e.lat, e.lon);
  if (mapView.calibration.some((c) => Math.hypot(c.e - here.e, c.n - here.n) < 10))
    return log("err", `${e.entityId} is within 10 m of an earlier point - move it (or pick another entity) first`);
  pickSnapshot = { id: e.entityId, lat: e.lat, lon: e.lon };
  const running = /Running/.test($("clock").textContent);
  calibHint(`Click the REAL position of ${e.entityId} on the photo (where it stands in Unreal)${running ? " - pause the clock first, it is moving" : ""}. Esc cancels.`);
  setMode("calibrate");
};

function calibrateClick(pixel) {
  if (!pickSnapshot) return;
  mapView.addCalibrationPoint(pixel, pickSnapshot.lat, pickSnapshot.lon, pickSnapshot.id);
  log("in", `calibration point C${mapView.calibration.length}: ${pickSnapshot.id}`);
  pickSnapshot = null;
  calibHint(null);
  setMode("pan");
}

function calibrationInfo(points, fit) {
  const box = $("calibInfo");
  box.innerHTML = "";
  const warnings = [];
  if (!points.length) box.textContent = "no points";
  points.forEach((p, i) => {
    const row = document.createElement("div");
    const r = fit ? fit.residuals[i] : null;
    row.textContent = `C${i + 1}  ${p.label}  ${r === null ? "" : "error " + r.toFixed(1) + " m"}`;
    if (r !== null && r > 3) row.className = "bad";
    const del = Object.assign(document.createElement("button"), { textContent: "x", title: "remove this point" });
    del.style.marginLeft = "6px";
    del.onclick = () => mapView.removeCalibrationPoint(i);
    row.appendChild(del);
    box.appendChild(row);
  });
  if (fit) {
    const cur = currentMap.affine;
    const curScale = Math.hypot(cur[0], cur[3]);
    const curRot = (Math.atan2(cur[3], cur[0]) * 180) / Math.PI;
    const scaleChange = (fit.metresPerPixel / curScale - 1) * 100;
    const rotChange = fit.rotationDeg - curRot;
    const summary = document.createElement("div");
    summary.textContent = `fit: ${(fit.metresPerPixel * 100).toFixed(2)} cm/px (${scaleChange >= 0 ? "+" : ""}${scaleChange.toFixed(1)}%), rotation ${fit.rotationDeg.toFixed(2)}°, rms ${fit.rmsM.toFixed(2)} m`;
    box.appendChild(summary);
    if (Math.abs(scaleChange) > 10) warnings.push(`scale changes by ${scaleChange.toFixed(0)}%`);
    if (Math.abs(rotChange) > 5) warnings.push(`rotation changes by ${rotChange.toFixed(1)}°`);
    if (points.length >= 3 && fit.rmsM > 3) warnings.push("large errors - check the red points");
    let spread = 0;
    for (const a of points) for (const b of points) spread = Math.max(spread, Math.hypot(a.e - b.e, a.n - b.n));
    if (spread < 150) warnings.push(`points only ${spread.toFixed(0)} m apart - spread them across the map (150 m or more), otherwise scale and rotation are guessed`);
  }
  if (points.length && points.length < 3) {
    const need = document.createElement("div");
    need.textContent = `${3 - points.length} more point(s) needed (3 or more, far apart)`;
    box.appendChild(need);
  }
  if (warnings.length) {
    const w = document.createElement("div");
    w.className = "bad";
    w.textContent = "Check: " + warnings.join("; ");
    box.appendChild(w);
  }
  $("calibSave").disabled = !(fit && points.length >= 3);
  $("calibSave").dataset.warn = warnings.join("; ");
  mapView.applyAffine(fit ? fit.affine : currentMap.affine); // preview
  if (view3d) view3d.applyAffine(fit ? fit.affine : currentMap.affine);
}

$("calibUndo").onclick = () => {
  if (mapView.calibration.length) mapView.removeCalibrationPoint(mapView.calibration.length - 1);
};
$("calibClear").onclick = () => mapView.clearCalibration();
$("calibSave").onclick = async () => {
  const fit = mapView.fitCalibration();
  if (!fit || mapView.calibration.length < 3) return;
  const warn = $("calibSave").dataset.warn;
  if (warn && !confirm(`This calibration looks suspicious (${warn}). Save anyway?`)) return;
  const points = mapView.calibration.map((p) => ({ x: p.x, y: p.y, lat: p.lat, lon: p.lon, entity: p.label }));
  const res = await fetch(`/api/maps/${currentMap.id}/georef`, {
    method: "POST", headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ affine: fit.affine, points, rmsM: fit.rmsM }),
  });
  if (!res.ok) return log("err", "save failed: " + ((await res.json()).error || res.status));
  log("in", `calibration saved (${points.length} points, rms ${fit.rmsM.toFixed(2)} m)`);
  mapView.clearCalibration();
  await loadMaps();
};
$("calibReset").onclick = async () => {
  if (!confirm("Discard the saved calibration and go back to the default fit?")) return;
  await fetch(`/api/maps/${currentMap.id}/georef`, { method: "DELETE" });
  mapView.clearCalibration();
  await loadMaps();
};

// ---------------------------------------------------------------------------
// connection

function log(cls, text) {
  const line = document.createElement("div");
  line.className = cls;
  line.textContent = new Date().toISOString().substr(11, 8) + "  " + text;
  const box = $("log");
  box.appendChild(line);
  while (box.childNodes.length > 300) box.removeChild(box.firstChild);
  box.scrollTop = box.scrollHeight;
}

function send(type, body = {}) {
  if (!ws || ws.readyState !== WebSocket.OPEN) return log("err", "not connected");
  const id = "c-" + nextId++;
  pending.set(id, type);
  ws.send(JSON.stringify({ v: 1, type, id, ts: Date.now(), body }));
  log("out", "→ " + type + " " + JSON.stringify(body));
}

function connect() {
  ws = new WebSocket((location.protocol === "https:" ? "wss://" : "ws://") + location.host + "/api");
  ws.onopen = () => { retryMs = 1000; };
  ws.onmessage = (e) => handle(JSON.parse(e.data));
  ws.onclose = async () => {
    setGenerator(null);
    const res = await fetch("/api/me").catch(() => null);
    if (res && res.status === 401) return (location.href = "/login.html");
    setTimeout(connect, retryMs);
    retryMs = Math.min(retryMs * 2, 10000);
  };
}

function setGenerator(state) {
  const genText = state === null ? "gateway offline" : state;
  $("gen").dataset.raw = genText;
  $("gen").textContent = window.I18N ? I18N.t("gen." + genText, genText) : genText;
  $("gen").className = state === "connected" ? "ok" : "bad";
}

function applyRole(role) {
  me.role = role;
  $("who").textContent = `${me.user} · ${role}`;
  document.querySelectorAll(".op").forEach((el) => (el.disabled = !canOperate()));
  $("usersBox").hidden = role !== "admin";
  $("calibBox").hidden = role !== "admin";
  if (role === "admin") loadUsers();
  if (!canOperate() && mapView.mode === "add") setMode("pan");
  renderRoute();
}

function handle(msg) {
  const b = msg.body || {};
  const sentType = msg.id ? pending.get(msg.id) : undefined;
  if (msg.id) pending.delete(msg.id);
  switch (msg.type) {
    case "gateway":
      me.user = b.user;
      setGenerator(b.generator);
      applyRole(b.role);
      break;
    case "welcome":
      log("in", `← welcome: ${b.entities.length} entities`);
      scenario = b.scenario;
      if (!savedRoutes) snapshotRoutes();
      views((v) => v.setScenario(scenario));
      fillFiles(b.scenarios || []);
      applyState(b);
      if (!selected && b.entities.length) select(b.entities[0].entityId);
      else renderRoute();
      ueStreamMode = false; // a (re)started generator starts with its panel shown
      setUeStreamMode(in3d && src3d === "unreal");
      ueEditSent = "";
      sendUeEdit();
      break;
    case "state":
      if ($("showState").checked) log("in", "← state " + JSON.stringify(b.clock));
      applyState(b);
      break;
    case "scenario":
      scenario = b;
      if (!savedRoutes) snapshotRoutes(); // first scenario after connecting / loading = the saved one
      views((v) => v.setScenario(scenario));
      renderRoute();
      break;
    case "view":
      applyUeView(b);
      break;
    case "event":
      log("ev", `← ${b.type} ${b.entityId || ""} ${b.data && Object.keys(b.data).length ? JSON.stringify(b.data) : ""}`);
      window.dispatchEvent(new CustomEvent("simspark:event", { detail: b }));
      break;
    case "ack":
      log("in", `← ok ${b.command}${b.message ? ": " + b.message : ""}`);
      if (b.command === "scenario.save") snapshotRoutes();
      if (b.command === "entity.add" && b.entityId) select(b.entityId);
      if (b.command === "scenario.load") savedRoutes = null; // the next scenario message is the loaded file
      if (b.scenarios) fillFiles(b.scenarios);
      break;
    case "error":
      log("err", `← ${b.code}: ${b.message}`);
      if (sentType === "route.move") mapView.setScenario(scenario); // undo the optimistic drag
      break;
  }
}

function applyState(b) {
  const c = b.clock || {};
  const text = c.state ? `${c.state}   T = ${(+c.simTime).toFixed(1)} s   x${c.timeScale}` : "-";
  $("clock").textContent = text;
  $("clock").className = c.state === "Running" ? "ok" : "dim";
  $("clockTop").textContent = text;
  window.dispatchEvent(new CustomEvent("simspark:clock", { detail: c }));
  entities = {};
  const tbody = $("entities").tBodies[0];
  tbody.innerHTML = "";
  for (const e of b.entities || []) {
    entities[e.entityId] = e;
    const m = e.motion || {}, r = e.route || {};
    const tr = document.createElement("tr");
    tr.dataset.id = e.entityId;
    if (e.entityId === selected) tr.className = "sel";
    const unsaved = isUnsavedEntity(e.entityId);
    if (unsaved) tr.classList.add("unsaved");
    const cells = [e.entityId + (unsaved || routeDirty(e.entityId) ? " *" : ""), e.speedMps.toFixed(1), r.count ? `${r.index + 1}/${r.count}` : "-", m.blocked ? `BLOCKED ${m.blockedBy}` : r.complete ? "complete" : m.pathStatus || ""];
    cells.forEach((t, i) => {
      const td = document.createElement("td");
      td.textContent = t;
      if (i === 3 && m.blocked) td.className = "bad";
      tr.appendChild(td);
    });
    tbody.appendChild(tr);
  }
  // removed during Play and not saved yet: shown struck through until the scenario is saved
  for (const id of (scenario && scenario.removedUnsaved) || []) {
    const tr = document.createElement("tr");
    tr.className = "removed";
    [id + " *", "", "", I18N.t("ent.removedUnsaved", "removed - not saved")].forEach((t) => {
      const td = document.createElement("td");
      td.textContent = t;
      tr.appendChild(td);
    });
    tbody.appendChild(tr);
  }
  updateUnsavedNotes();
  views((v) => v.setState(b.entities || []));
  window.dispatchEvent(new CustomEvent("simspark:state"));
  fillEntitySelect(Object.keys(entities));
  syncControls();
}

// the table is redrawn on every state message: pick the row on press, not on click
$("entities").tBodies[0].addEventListener("pointerdown", (ev) => {
  const tr = ev.target.closest("tr");
  if (tr && tr.dataset.id) select(tr.dataset.id);
});

// ---- entities added / removed during Play: marked with * until the scenario is saved
function isUnsavedEntity(id) {
  const e = ((scenario && scenario.entities) || []).find((x) => x.id === id);
  return !!(e && e.unsaved);
}
function updateUnsavedNotes() {
  const ents = (scenario && scenario.entities) || [];
  const added = ents.filter((e) => e.unsaved).length;
  const removed = ((scenario && scenario.removedUnsaved) || []).length;
  const routes = ents.filter((e) => routeDirty(e.id)).length;
  const parts = [];
  if (added) parts.push(I18N.t("ent.nAdded", "{n} added").replace("{n}", added));
  if (removed) parts.push(I18N.t("ent.nRemoved", "{n} removed").replace("{n}", removed));
  if (routes) parts.push(I18N.t("ent.nRoutes", "{n} routes changed").replace("{n}", routes));
  const text = parts.length ? "* " + I18N.t("ent.unsaved", "Not saved") + ": " + parts.join(", ") : "";
  $("unsavedNote").textContent = added || removed ? text : "";
  $("saveDirty").textContent = text;
  // the scenario Unreal loads when Play starts (the last one saved or loaded)
  const st = (scenario && scenario.startup) || {};
  $("startupName").textContent = st.name || "-";
  $("loadOnPlay").checked = !!st.loadOnPlay;
  $("loadOnPlay").disabled = !st.name || !canOperate();
  // templates: any entity of the scenario can be copied
  const sel = $("addTemplate");
  const ids = ents.map((e) => e.id);
  if (sel.dataset.key !== ids.join("|")) {
    const keep = sel.value;
    sel.dataset.key = ids.join("|");
    sel.replaceChildren(...ids.map((id) => new Option(id, id)));
    if (ids.includes(keep)) sel.value = keep;
    else if (selected && ids.includes(selected)) sel.value = selected;
  }
}
$("addEntity").onclick = () => {
  if (!$("addTemplate").value) return;
  pendingAdd = $("addTemplate").value;
  setMode("add");
  pendingAdd = $("addTemplate").value; // setMode keeps it in "add"
  $("addEntity").classList.add("on");
  log("in", I18N.t("ent.clickMap", "Click on the map where to put it"));
};
// ---- start heading: the direction it faces at the start (compass, 0 = north)
function startOf(id) {
  const e = ((scenario && scenario.entities) || []).find((x) => x.id === id);
  return e && e.start;
}
function setStartHeading(deg) {
  const s = startOf(selected);
  if (!selected || !s) return log("err", "no start position for this entity");
  const h = ((Math.round(deg) % 360) + 360) % 360;
  $("startHeading").value = h;
  send("entity.setStartPose", { entityId: selected, lat: s.lat, lon: s.lon, headingDeg: h });
}
function syncStartHeading() {
  const s = startOf(selected);
  if (s && typeof s.headingDeg === "number" && document.activeElement !== $("startHeading"))
    $("startHeading").value = ((Math.round(s.headingDeg) % 360) + 360) % 360;
}
$("headLeft").onclick = () => setStartHeading((+$("startHeading").value || 0) - 15);
$("headRight").onclick = () => setStartHeading((+$("startHeading").value || 0) + 15);
$("headSet").onclick = () => setStartHeading(+$("startHeading").value || 0);
$("startHeading").onkeydown = (e) => { if (e.key === "Enter") setStartHeading(+e.target.value || 0); };

$("loadOnPlay").onchange = (e) => send("scenario.setStartup", { loadOnPlay: e.target.checked });

let removeArmedFor = null;
$("removeEntity").onclick = () => {
  if (!selected) return;
  // two clicks: the first arms the button for 3 s
  if (removeArmedFor !== selected) {
    removeArmedFor = selected;
    $("removeEntity").classList.add("armed");
    $("removeEntity").textContent = I18N.t("ent.removeConfirm", "Click again to remove") + ` ${selected}`;
    setTimeout(() => { removeArmedFor = null; $("removeEntity").classList.remove("armed"); $("removeEntity").textContent = I18N.t("ent.remove", "Remove from the scenario"); }, 3000);
    return;
  }
  send("entity.remove", { entityId: selected });
  removeArmedFor = null;
  $("removeEntity").classList.remove("armed");
  $("removeEntity").textContent = I18N.t("ent.remove", "Remove from the scenario");
};

function fillEntitySelect(ids) {
  const sel = $("entitySel");
  if (Array.from(sel.options).map((o) => o.value).join("|") !== ids.join("|")) {
    sel.innerHTML = "";
    for (const id of ids) sel.add(new Option(id, id));
  }
  if (selected && sel.value !== selected) sel.value = selected;
}
$("entitySel").onchange = (ev) => select(ev.target.value);

function select(id) {
  selected = id;
  $("entitySel").value = id;
  document.querySelectorAll("#entities tbody tr").forEach((tr) => tr.classList.toggle("sel", tr.dataset.id === id));
  views((v) => v.setSelected(id));
  sendUeEdit();
  syncControls(true);
  renderRoute();
  window.dispatchEvent(new CustomEvent("simspark:select", { detail: id }));
}

function syncControls(force) {
  const e = entities[selected];
  if (!e) return;
  const m = e.motion || {};
  if (force || document.activeElement !== $("cruise")) $("cruise").value = m.cruiseMps;
  $("pathPlanning").checked = !!m.usePathPlanning;
  $("avoidObstacles").checked = !!m.avoidObstacles;
  $("loopRoute").checked = !!m.loopRoute;
  syncStartHeading();
  renderOrders(force);
  // mobility profiles come with the scenario (Config/SimSpark/Mobility.json in Unreal)
  const sel = $("mobility");
  const profiles = (scenario && scenario.mobilityProfiles) || [];
  const key = profiles.map((p) => p.name).join("|");
  if (sel.dataset.key !== key) {
    sel.dataset.key = key;
    sel.replaceChildren(...profiles.map((p) => new Option(I18N.t("mob." + p.name, p.label), p.name)));
  }
  sel.disabled = !profiles.length || !canOperate();
  if (m.mobility && document.activeElement !== sel) sel.value = m.mobility;
  $("pathStatus").textContent = m.pathStatus || "";
}

// ---- behaviour (6.1): own routine on/off, the order running, and a button per order it may get
const behaviorLabel = (kind) => {
  const info = ((scenario && scenario.behaviorKinds) || []).find((k) => k.kind === kind);
  return I18N.t("beh." + kind, info ? info.label : kind);
};
let ordersKey = "";
function renderOrders(force) {
  const e = entities[selected];
  const b = (e && e.behavior) || null;
  const box = $("orderButtons");
  if (!b) {
    box.replaceChildren();
    $("routineKind").textContent = "";
    $("behaviorDetail").textContent = "";
    ordersKey = "";
    return;
  }
  $("routineOn").checked = !!b.routineOn;
  $("routineOn").disabled = b.routine === "none" || !canOperate();
  $("routineKind").textContent = b.routine === "none" ? I18N.t("beh.noRoutine", "(follows its route)") : behaviorLabel(b.routine);
  $("behaviorDetail").textContent = pendingOrder ? I18N.t("beh.pickPoint", "Click the point on the map") : b.detail || "";
  const key = [selected, (b.orders || []).join(","), b.order, pendingOrder, canOperate()].join("|");
  if (!force && key === ordersKey) return;
  ordersKey = key;
  const kinds = (scenario && scenario.behaviorKinds) || [];
  const buttons = (b.orders || []).map((kind) => {
    const info = kinds.find((k) => k.kind === kind) || { kind, needs: "none" };
    const btn = document.createElement("button");
    btn.className = "op" + (b.order === kind || pendingOrder === kind ? " on" : "");
    btn.textContent = behaviorLabel(kind);
    btn.disabled = !canOperate();
    btn.onclick = () => giveOrder(info);
    return btn;
  });
  const cancel = document.createElement("button");
  cancel.className = "op";
  cancel.textContent = I18N.t("beh.cancel", "Cancel order");
  cancel.disabled = !canOperate() || !b.order;
  cancel.onclick = () => send("entity.cancelOrder", { entityId: selected });
  box.replaceChildren(...buttons, cancel);
}
function giveOrder(info) {
  $("orderTargetRow").hidden = true;
  if (info.needs === "point") {
    pendingOrder = info.kind;
    setMode("add");
    pendingOrder = info.kind; // setMode leaves it alone in "add"
    renderOrders(true);
    return;
  }
  if (info.needs === "entity") {
    const others = Object.keys(entities).filter((id) => id !== selected).sort();
    $("orderTarget").replaceChildren(...others.map((id) => new Option(entities[id].foreign ? `${id} (${entities[id].ownerId || "foreign"})` : id, id)));
    $("orderTargetRow").hidden = false;
    $("orderTargetGo").onclick = () => {
      send("entity.order", { entityId: selected, kind: info.kind, targetId: $("orderTarget").value });
      $("orderTargetRow").hidden = true;
    };
    return;
  }
  send("entity.order", { entityId: selected, kind: info.kind });
}
$("orderTargetCancel").onclick = () => ($("orderTargetRow").hidden = true);
$("routineOn").onchange = (e) => send("entity.setRoutine", { entityId: selected, on: e.target.checked });

function renderRoute() {
  const tbody = $("route").tBodies[0];
  tbody.innerHTML = "";
  const ent = scenario && (scenario.entities || []).find((x) => x.id === selected);
  if (!ent) return;
  const op = canOperate();
  const base = baselineRoute(ent); // null: nothing to compare with
  const same = (a, b) => !!a && !!b && a.lat.toFixed(7) === b.lat.toFixed(7) && a.lon.toFixed(7) === b.lon.toFixed(7);
  ent.route.forEach((p, i) => {
    const tr = document.createElement("tr");
    const num = document.createElement("td");
    const changed = !!base && !same(p, base[i]);
    num.textContent = changed ? `${i + 1} *` : i + 1;
    if (changed) {
      tr.className = "changed";
      num.title = base[i]
        ? I18N.t("sel.pointWas", "Saved position") + `: ${base[i].lat.toFixed(7)}, ${base[i].lon.toFixed(7)}`
        : I18N.t("sel.pointNew", "New point, not saved");
    }
    const lat = Object.assign(document.createElement("input"), { className: "num op", value: p.lat.toFixed(7), disabled: !op });
    const lon = Object.assign(document.createElement("input"), { className: "num op", value: p.lon.toFixed(7), disabled: !op });
    const commit = () => {
      const la = parseFloat(lat.value), lo = parseFloat(lon.value);
      if (Math.abs(la - p.lat) < 1e-9 && Math.abs(lo - p.lon) < 1e-9) return;
      send("route.move", { entityId: selected, index: i, lat: la, lon: lo });
    };
    lat.onchange = commit;
    lon.onchange = commit;
    const show = Object.assign(document.createElement("button"), { textContent: "Show" });
    show.onclick = () => mapView.centerOn(p.lat, p.lon, 60);
    const rm = Object.assign(document.createElement("button"), { className: "op", textContent: "Del", disabled: !op });
    rm.onclick = () => send("route.remove", { entityId: selected, index: i });
    const tdLat = document.createElement("td"), tdLon = document.createElement("td"), tdBtn = document.createElement("td");
    tdLat.appendChild(lat);
    tdLon.appendChild(lon);
    tdBtn.append(show, " ", rm);
    tr.append(num, tdLat, tdLon, tdBtn);
    tbody.appendChild(tr);
  });
  if (base && base.length > ent.route.length) {
    const tr = document.createElement("tr");
    tr.className = "changed";
    const td = Object.assign(document.createElement("td"), { colSpan: 4 });
    td.textContent = I18N.t("sel.pointsRemoved", "Points removed, not saved") + ": " + (base.length - ent.route.length);
    tr.appendChild(td);
    tbody.appendChild(tr);
  }
  updateRouteSaveRow();
}

// ---------------------------------------------------------------------------
// Unsaved route changes: a route edited here or in Unreal (dragging a point) is kept in the running
// scenario only until it is saved to the scenario file.

let savedRoutes = null; // entityId -> {key, route} as saved (null: take the next scenario message)
const routeKey = (ent) => JSON.stringify([ent.loopRoute ? 1 : 0, ...(ent.route || []).map((p) => [p.lat.toFixed(7), p.lon.toFixed(7)])]);
function snapshotRoutes() {
  savedRoutes = {};
  for (const ent of (scenario && scenario.entities) || [])
    savedRoutes[ent.id] = { key: routeKey(ent), route: (ent.route || []).map((p) => ({ lat: p.lat, lon: p.lon })) };
  renderRoute(); // also updates the save row
}
/** The route to compare points with: the level's (from Unreal) or the last saved file's. */
function baselineRoute(ent) {
  if (typeof ent.routeDirty === "boolean") return ent.routeDirty ? ent.levelRoute || [] : null;
  const saved = savedRoutes && savedRoutes[ent.id];
  return saved && saved.key !== routeKey(ent) ? saved.route : null;
}
// Unreal (in the editor) reports routeDirty itself: the route differs from the one in the level.
// Without it (packaged generator, mock) the route is compared with the last saved scenario file.
function routeDirty(id) {
  if (!scenario) return false;
  const ent = (scenario.entities || []).find((x) => x.id === id);
  if (!ent) return false;
  if (typeof ent.routeDirty === "boolean") return ent.routeDirty;
  return !!savedRoutes && (!savedRoutes[id] || savedRoutes[id].key !== routeKey(ent));
}
function updateRouteSaveRow() {
  const dirty = (scenario && scenario.entities || []).filter((x) => routeDirty(x.id)).map((x) => x.id);
  $("routeSaveRow").hidden = !dirty.length;
  $("routeDirtyText").textContent = dirty.length
    ? I18N.t("sel.routeDirty", "Route changed, not saved") + (dirty.length > 1 || dirty[0] !== selected ? ": " + dirty.join(", ") : "")
    : "";
}
$("saveRoute").onclick = () => {
  const dirty = ((scenario && scenario.entities) || []).filter((x) => routeDirty(x.id));
  const inLevel = dirty.filter((x) => typeof x.routeDirty === "boolean");
  inLevel.forEach((x) => send("route.commit", { entityId: x.id }));
  if (inLevel.length < dirty.length) send("scenario.save", { name: $("saveName").value });
};

function fillFiles(names) {
  const sel = $("files");
  const keep = sel.value;
  sel.innerHTML = "";
  for (const n of names) sel.add(new Option(n, n));
  if (names.includes(keep)) sel.value = keep;
}

// ---- admin: users

async function loadUsers(res) {
  res = res || (await fetch("/api/users"));
  const data = await res.json();
  if (!res.ok) return ($("usersMsg").textContent = data.error || "error");
  $("usersMsg").textContent = "";
  if (!$("newRole").options.length) for (const r of data.roles || ROLES) $("newRole").add(new Option(r, r));
  const tbody = $("users").tBodies[0];
  tbody.innerHTML = "";
  for (const u of data.users) {
    const tr = document.createElement("tr");
    for (const t of [u.name, u.role]) {
      const td = document.createElement("td");
      td.textContent = t;
      tr.appendChild(td);
    }
    const del = Object.assign(document.createElement("button"), { textContent: "Delete", disabled: u.name === me.user });
    del.onclick = async () => {
      if (confirm(`Delete user ${u.name}?`)) loadUsers(await fetch("/api/users/" + encodeURIComponent(u.name), { method: "DELETE" }));
    };
    const td = document.createElement("td");
    td.appendChild(del);
    tr.appendChild(td);
    tbody.appendChild(tr);
  }
}

$("addUser").onclick = async () => {
  const body = { name: $("newName").value.trim(), password: $("newPassword").value, role: $("newRole").value };
  await loadUsers(await fetch("/api/users", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) }));
  $("newPassword").value = "";
};

// ---- controls

document.querySelectorAll("[data-cmd]").forEach((b) => (b.onclick = () => send(b.dataset.cmd)));
const scaleNow = () => { const m = $("clock").textContent.match(/x([\d.]+)/); return m ? +m[1] : 1; };
$("slower").onclick = () => send("clock.setTimeScale", { timeScale: scaleNow() / 2 });
$("faster").onclick = () => send("clock.setTimeScale", { timeScale: scaleNow() * 2 });
$("setCruise").onclick = () => send("entity.setMotion", { entityId: selected, speedMps: +$("cruise").value });
$("mobility").onchange = (e) => send("entity.setMotion", { entityId: selected, mobility: e.target.value });
$("pathPlanning").onchange = (e) => send("entity.setMotion", { entityId: selected, usePathPlanning: e.target.checked });
$("avoidObstacles").onchange = (e) => send("entity.setMotion", { entityId: selected, avoidObstacles: e.target.checked });
$("loopRoute").onchange = (e) => send("entity.setMotion", { entityId: selected, loopRoute: e.target.checked });
$("focus").onclick = () => send("view.focus", { entityId: selected });
$("focusMap").onclick = () => { const e = entities[selected]; if (e) mapView.centerOn(e.lat, e.lon, 80); };
$("clearRoute").onclick = () => { if (confirm(`Clear the route of ${selected}?`)) send("route.clear", { entityId: selected }); };
$("refresh").onclick = () => send("scenario.list");
$("save").onclick = () => send("scenario.save", { name: $("saveName").value });
$("load").onclick = () => send("scenario.load", { name: $("files").value });
$("logout").onclick = async () => {
  await fetch("/api/logout", { method: "POST" });
  location.href = "/login.html";
};

loadMaps();
connect();
