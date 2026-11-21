"use strict";
// Scenario control page served by the gateway. Talks to wss://<host>/api (session cookie).

const $ = (id) => document.getElementById(id);
const ROLES = ["viewer", "uut-operator", "operator", "admin"];
let ws = null, nextId = 1, selected = null, scenario = null, entities = {}, me = { user: "", role: "viewer" }, retryMs = 1000;

function log(cls, text) {
  const line = document.createElement("div");
  line.className = cls;
  line.textContent = new Date().toISOString().substr(11, 12) + "  " + text;
  const box = $("log");
  box.appendChild(line);
  while (box.childNodes.length > 400) box.removeChild(box.firstChild);
  box.scrollTop = box.scrollHeight;
}

function send(type, body = {}) {
  if (!ws || ws.readyState !== WebSocket.OPEN) return log("err", "not connected");
  ws.send(JSON.stringify({ v: 1, type, id: "c-" + nextId++, ts: Date.now(), body }));
  log("out", "→ " + type + " " + JSON.stringify(body));
}

function connect() {
  ws = new WebSocket((location.protocol === "https:" ? "wss://" : "ws://") + location.host + "/api");
  ws.onopen = () => { retryMs = 1000; };
  ws.onmessage = (e) => handle(JSON.parse(e.data));
  ws.onclose = async () => {
    setGenerator(null);
    // session expired -> back to login
    const res = await fetch("/api/me").catch(() => null);
    if (res && res.status === 401) return (location.href = "/login.html");
    setTimeout(connect, retryMs);
    retryMs = Math.min(retryMs * 2, 10000);
  };
}

function setGenerator(state) {
  $("gen").textContent = state === null ? "gateway offline" : state;
  $("gen").className = state === "connected" ? "ok" : "bad";
}

function applyRole(role) {
  me.role = role;
  $("who").textContent = `${me.user} · ${role}`;
  const canOperate = ROLES.indexOf(role) >= ROLES.indexOf("operator");
  document.querySelectorAll(".op").forEach((el) => (el.disabled = !canOperate));
  $("usersBox").hidden = role !== "admin";
  if (role === "admin") loadUsers();
}

function handle(msg) {
  const b = msg.body || {};
  switch (msg.type) {
    case "gateway":
      me.user = b.user;
      setGenerator(b.generator);
      applyRole(b.role);
      break;
    case "welcome":
      log("in", `← welcome: ${b.entities.length} entities`);
      scenario = b.scenario;
      fillFiles(b.scenarios || []);
      applyState(b);
      if (!selected && b.entities.length) select(b.entities[0].entityId);
      else renderRoute();
      break;
    case "state":
      if ($("showState").checked) log("in", "← state " + JSON.stringify(b.clock));
      applyState(b);
      break;
    case "scenario":
      log("in", "← scenario (structure changed)");
      scenario = b;
      renderRoute();
      break;
    case "event":
      log("ev", `← event ${b.type} ${b.entityId || ""} ${JSON.stringify(b.data)}`);
      break;
    case "ack":
      log("in", `← ack ${b.command}${b.message ? ": " + b.message : ""}`);
      if (b.scenarios) fillFiles(b.scenarios);
      break;
    case "error":
      log("err", `← error ${b.code}: ${b.message}`);
      break;
    default:
      log("in", "← " + msg.type);
  }
}

function applyState(b) {
  const c = b.clock || {};
  $("clock").textContent = c.state ? `${c.state}   T = ${(+c.simTime).toFixed(1)} s   x${c.timeScale}   (${c.fixedStepHz} Hz)` : "-";
  $("clock").className = c.state === "Running" ? "ok" : "dim";
  entities = {};
  const tbody = $("entities").tBodies[0];
  tbody.innerHTML = "";
  for (const e of b.entities || []) {
    entities[e.entityId] = e;
    const m = e.motion || {}, r = e.route || {};
    const tr = document.createElement("tr");
    tr.dataset.id = e.entityId;
    if (e.entityId === selected) tr.className = "sel";
    const cells = [e.entityId, e.lat.toFixed(7), e.lon.toFixed(7), e.alt.toFixed(1), e.headingDeg.toFixed(0), e.speedMps.toFixed(1),
      r.count ? `${r.index + 1}/${r.count}` : "-", m.blocked ? `BLOCKED ${m.blockedBy}` : r.complete ? "complete" : m.pathStatus || ""];
    cells.forEach((text, i) => {
      const td = document.createElement("td");
      td.textContent = text;
      if (i === 7 && m.blocked) td.className = "bad";
      tr.appendChild(td);
    });
    tbody.appendChild(tr);
  }
  fillEntitySelect(Object.keys(entities));
  syncControls();
}

// the table is redrawn on every state message: pick the row on press, not on click
$("entities").tBodies[0].addEventListener("pointerdown", (ev) => {
  const tr = ev.target.closest("tr");
  if (tr && tr.dataset.id) select(tr.dataset.id);
});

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
  syncControls(true);
  renderRoute();
}

function syncControls(force) {
  const e = entities[selected];
  if (!e) return;
  const m = e.motion || {};
  if (force || document.activeElement !== $("cruise")) $("cruise").value = m.cruiseMps;
  $("pathPlanning").checked = !!m.usePathPlanning;
  $("avoidObstacles").checked = !!m.avoidObstacles;
  $("loopRoute").checked = !!m.loopRoute;
}

function renderRoute() {
  const tbody = $("route").tBodies[0];
  tbody.innerHTML = "";
  const ent = scenario && (scenario.entities || []).find((x) => x.id === selected);
  if (!ent) return;
  const canOperate = ROLES.indexOf(me.role) >= ROLES.indexOf("operator");
  ent.route.forEach((p, i) => {
    const tr = document.createElement("tr");
    const num = document.createElement("td");
    num.textContent = i + 1;
    const lat = Object.assign(document.createElement("input"), { className: "num op", value: p.lat.toFixed(7), disabled: !canOperate });
    const lon = Object.assign(document.createElement("input"), { className: "num op", value: p.lon.toFixed(7), disabled: !canOperate });
    const mv = Object.assign(document.createElement("button"), { className: "op", textContent: "Move", disabled: !canOperate });
    const rm = Object.assign(document.createElement("button"), { className: "op", textContent: "Remove", disabled: !canOperate });
    const fc = Object.assign(document.createElement("button"), { textContent: "Focus" });
    mv.onclick = () => send("route.move", { entityId: selected, index: i, lat: +lat.value, lon: +lon.value });
    rm.onclick = () => send("route.remove", { entityId: selected, index: i });
    fc.onclick = () => send("view.focus", { lat: +lat.value, lon: +lon.value });
    const tdLat = document.createElement("td"), tdLon = document.createElement("td"), tdBtn = document.createElement("td");
    tdLat.appendChild(lat);
    tdLon.appendChild(lon);
    tdBtn.append(mv, " ", rm, " ", fc);
    tr.append(num, tdLat, tdLon, tdBtn);
    tbody.appendChild(tr);
  });
}

function fillFiles(names) {
  const sel = $("files");
  sel.innerHTML = "";
  for (const n of names) sel.add(new Option(n, n));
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
    for (const text of [u.name, u.role, (u.created || "").substr(0, 10)]) {
      const td = document.createElement("td");
      td.textContent = text;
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
$("pathPlanning").onchange = (e) => send("entity.setMotion", { entityId: selected, usePathPlanning: e.target.checked });
$("avoidObstacles").onchange = (e) => send("entity.setMotion", { entityId: selected, avoidObstacles: e.target.checked });
$("loopRoute").onchange = (e) => send("entity.setMotion", { entityId: selected, loopRoute: e.target.checked });
$("focus").onclick = () => send("view.focus", { entityId: selected });
$("addPoint").onclick = () => {
  const body = { entityId: selected, lat: +$("addLat").value, lon: +$("addLon").value };
  if ($("addIndex").value !== "") body.index = +$("addIndex").value - 1;
  send("route.add", body);
};
$("clearRoute").onclick = () => send("route.clear", { entityId: selected });
$("refresh").onclick = () => send("scenario.list");
$("save").onclick = () => send("scenario.save", { name: $("saveName").value });
$("load").onclick = () => send("scenario.load", { name: $("files").value });
$("logout").onclick = async () => {
  await fetch("/api/logout", { method: "POST" });
  location.href = "/login.html";
};

connect();
