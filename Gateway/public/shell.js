"use strict";
// UI shell of the new interface: workspaces, the panels (step 5.3), the persistent run bar, the
// floating entity card and waypoint editor, the minimap, the event log, language and display.
// It reads the page state kept by app.js (entities, selected, scenario, in3d...) and sends the
// same commands; it adds no simulation logic.

(function () {
  const $ = (id) => document.getElementById(id);
  const T = (k, f) => I18N.t(k, f);
  const esc = (v) => String(v == null ? "" : v).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
  const WS = ["scenario", "entities", "plans", "run", "analysis", "settings"];
  let ws = "scenario";
  try { ws = localStorage.getItem("simspark.ws") || "scenario"; } catch (e) { /* storage off */ }

  const list = () => (typeof entities !== "undefined" ? Object.values(entities) : []);
  const sel = () => (typeof selected !== "undefined" ? selected : null);
  const selState = () => list().find((e) => e.entityId === sel() && !e.foreign);
  const is3d = () => typeof in3d !== "undefined" && in3d;
  const pad = (n) => String(Math.floor(n)).padStart(2, "0");
  const hms = (s) => `${pad(s / 3600)}:${pad((s % 3600) / 60)}:${pad(s % 60)}`;
  let clock = {};
  const events = [];
  let currentScenario = "";

  // ======================================================================= panels
  // default arrangement (like the reference): entities + selected on the left, minimap + events
  // on the right, scenario files and display at the bottom on both sides of the run bar
  const P = {};
  P.entities = Panels.add($("entitiesPanel"), {
    edge: "left", weight: 0.8,
    peek: () => {
      const all = list(), own = all.filter((e) => !e.foreign), s0 = selState();
      const blocked = all.filter((e) => e.motion && e.motion.blocked).length;
      return `<div class="peek-line"><span class="dim">${esc(T("peek.selected"))}:</span> <b class="ltr">${esc(sel() || "-")}</b>${s0 ? ` <span class="dim ltr">${(+s0.speedMps || 0).toFixed(1)} m/s</span>` : ""}</div>
        <div class="peek-line dim">${own.length} ${esc(T("peek.entities"))}${all.length - own.length ? ` · ${all.length - own.length} ${esc(T("peek.foreign"))}` : ""}${blocked ? ` · <span class="bad">${blocked} ${esc(T("peek.blocked"))}</span>` : ""}</div>`;
    },
  });
  P.selected = Panels.add($("selectedPanel"), {
    edge: "left", weight: 1.6,
    peek: () => {
      const e = selState();
      if (!e) return `<div class="peek-line dim">${esc(T("sel.none"))}</div>`;
      const m = e.motion || {}, r = e.route || {};
      return `<div class="peek-line"><b class="ltr">${esc(e.entityId)}</b> · <span class="ltr">${(+e.speedMps || 0).toFixed(1)} m/s</span> · ${esc(T("col.wp"))} <span class="ltr">${r.count ? `${r.index + 1}/${r.count}` : "-"}</span></div>
        <div class="peek-line ${m.blocked ? "bad" : "dim"}">${esc(statusText(e))}</div>`;
    },
  });
  P.minimap = Panels.add($("minimapPanel"), { edge: "right", weight: 0.9, when: () => is3d() });
  P.events = Panels.add($("eventsPanel"), {
    edge: "right", weight: 1.1,
    peek: () => {
      const last = events[events.length - 1];
      const warn = events.filter((e) => e.type === "Blocked").length;
      return `<div class="peek-line">${last ? `<span class="ltr dim">${esc(last.time)}</span> <b class="ltr">${esc(last.entityId || "")}</b> ${esc(evName(last.type))}` : `<span class="dim">${esc(T("ev.none"))}</span>`}</div>
        <div class="peek-line dim">${events.length} ${esc(T("ev.count"))}${warn ? ` · <span class="bad">${warn} ${esc(T("ev.warnings"))}</span>` : ""}</div>`;
    },
  });
  P.scenario = Panels.add($("scenarioPanel"), {
    edge: "bottom",
    peek: () => `<div class="peek-line"><span class="dim">${esc(T("files.current"))}:</span> <b class="ltr">${esc(currentScenario || "-")}</b></div>`,
  });
  P.display = Panels.add($("displayPanel"), {
    edge: "bottom",
    peek: () => `<div class="peek-line dim">${esc(T("display.peek"))}</div>`,
  });
  P.plans = Panels.add($("plansPanel"), { edge: "left" });
  P.analysis = Panels.add($("analysisPanel"), { edge: "left" });
  P.settings = Panels.add($("settingsPanel"), { edge: "left" });

  // ======================================================================= workspaces
  function setWorkspace(name) {
    if (!WS.includes(name)) name = "scenario";
    ws = name;
    try { localStorage.setItem("simspark.ws", ws); } catch (e) { /* storage off */ }
    document.querySelectorAll("#workspaces button").forEach((b) => b.classList.toggle("on", b.dataset.ws === ws));
    Panels.setWorkspace(ws);
    window.dispatchEvent(new CustomEvent("simspark:layoutchange"));
  }
  document.querySelectorAll("#workspaces button").forEach((b) => (b.onclick = () => setWorkspace(b.dataset.ws)));

  // ======================================================================= selected entity
  function statusText(e) {
    const m = e.motion || {}, r = e.route || {};
    if (m.blocked) return `${T("st.blocked")}: ${m.blockedBy || "?"}`;
    if (r.complete) return T("st.arrived");
    if ((+e.speedMps || 0) > 0.05) return T("st.moving");
    return m.pathStatus || T("st.stopped");
  }
  function info(e) {
    if (!e) return `<span class="dim">${esc(T("sel.none"))}</span>`;
    const m = e.motion || {};
    const row = (k, v, cls = "") => `<span class="k">${esc(T(k))}</span><span class="v ${cls}">${v}</span>`;
    const r = e.route || {};
    return row("info.type", esc(e.entityType || "-"))
      + row("col.wp", `<span class="ltr">${r.count ? `${r.index + 1}/${r.count}` : "-"}</span>`)
      + row("info.status", esc(statusText(e)), m.blocked ? "bad" : "")
      + row("info.speed", `<span class="ltr">${(+e.speedMps || 0).toFixed(1)} m/s · ${((+e.speedMps || 0) * 3.6).toFixed(0)} km/h</span>`)
      + row("info.heading", `<span class="ltr">${(+e.headingDeg || 0).toFixed(0)}°</span>`)
      + row("info.position", `<span class="ltr">${(+e.lat).toFixed(6)}, ${(+e.lon).toFixed(6)}</span>`)
      + row("info.alt", `<span class="ltr">${(+e.alt || 0).toFixed(1)} m</span>`);
  }
  $("nextEntity").onclick = () => {
    const ids = list().filter((e) => !e.foreign).map((e) => e.entityId).sort();
    if (!ids.length) return;
    const i = ids.indexOf(sel());
    select(ids[(i + 1) % ids.length]);
  };

  // ======================================================================= entity card (floats next to the entity)
  const card = $("entityCard");
  let cardClosedFor = null;
  function cardHtml(e) {
    return `<div class="card-head"><svg><use href="#i-target"/></svg><b class="ltr">${esc(e.entityId)}</b><span class="spacer"></span>
        <button class="icon-btn" data-act="close" title="${esc(T("card.close"))}"><svg><use href="#i-close"/></svg></button></div>
      <div class="info-grid">${info(e)}</div>
      <div class="card-actions">
        <button data-act="show">${esc(T("sel.show"))}</button>
        <button data-act="camera" class="op">${esc(T("sel.camera"))}</button>
        <button data-act="follow">${esc(T("card.follow"))}</button>
      </div>`;
  }
  card.addEventListener("click", (ev) => {
    const b = ev.target.closest("button");
    if (!b) return;
    const a = b.dataset.act;
    if (a === "close") { cardClosedFor = sel(); card.hidden = true; }
    if (a === "show") $("focusMap").click();
    if (a === "camera") $("focus").click();
    if (a === "follow") {
      if (is3d() && view3d) view3d.follow = true;
      else { $("follow").checked = true; $("follow").dispatchEvent(new Event("change")); }
    }
  });
  function placeCard() {
    const e = selState();
    if (!e || !$("cardToggle").checked || cardClosedFor === sel()) { card.hidden = true; return; }
    const p = is3d() && typeof view3d !== "undefined" && view3d ? view3d.screenOf(e.lat, e.lon, e.alt) : (!is3d() ? mapView.screenOf(e.lat, e.lon) : null);
    if (!p) { card.hidden = true; return; }
    const html = cardHtml(e);
    if (html !== card._html) { card._html = html; card.innerHTML = html; }
    card.hidden = false;
    const s = document.querySelector(".stage").getBoundingClientRect();
    const w = card.offsetWidth, h = card.offsetHeight;
    // beside the entity, never on it: right and up, flipped when there is no room
    let x = p.x - s.left + 46, y = p.y - s.top - h - 18;
    if (x + w > s.width - 10) x = p.x - s.left - w - 46;
    if (y < 10) y = p.y - s.top + 30;
    card.style.left = Math.max(10, x) + "px";
    card.style.top = Math.max(10, Math.min(s.height - h - 10, y)) + "px";
  }

  // ======================================================================= waypoint editor (floats next to the waypoint)
  const wp = $("wpEditor");
  window.WaypointEditor = {
    open(id, index, point, mouse) {
      wp.dataset.id = id; wp.dataset.index = index;
      wp.innerHTML = `<div class="card-head"><svg><use href="#i-target"/></svg><b><span class="ltr">${esc(id)}</span> · ${esc(T("wp.point"))} ${index + 1}</b><span class="spacer"></span>
          <button class="icon-btn" data-act="close"><svg><use href="#i-close"/></svg></button></div>
        <div class="row"><span class="dim">lat</span><input id="wpLat" class="ltr op" size="13" value="${point.lat.toFixed(7)}"></div>
        <div class="row"><span class="dim">lon</span><input id="wpLon" class="ltr op" size="13" value="${point.lon.toFixed(7)}"></div>
        <div class="small dim">${esc(T("wp.pasteHint"))}</div>
        <div class="card-actions">
          <button class="op" data-act="apply">${esc(T("wp.apply"))}</button>
          <button class="op" data-act="insert">${esc(T("wp.insert"))}</button>
          <button class="op danger" data-act="delete">${esc(T("wp.delete"))}</button>
        </div>`;
      wp.hidden = false;
      const s = document.querySelector(".stage").getBoundingClientRect();
      const m = mouse || { x: s.left + s.width / 2, y: s.top + s.height / 2 };
      let x = m.x - s.left + 24, y = m.y - s.top + 24; // below-right of the point, so it stays visible
      if (x + wp.offsetWidth > s.width - 10) x = m.x - s.left - wp.offsetWidth - 24;
      if (y + wp.offsetHeight > s.height - 10) y = m.y - s.top - wp.offsetHeight - 24;
      wp.style.left = Math.max(10, x) + "px"; wp.style.top = Math.max(10, y) + "px";
      const lat = $("wpLat");
      lat.focus(); lat.select();
      lat.addEventListener("paste", (ev) => {
        const text = (ev.clipboardData || window.clipboardData).getData("text");
        const parts = text.split(/[,\s]+/).map(parseFloat).filter(Number.isFinite);
        if (parts.length >= 2) { ev.preventDefault(); lat.value = parts[0]; $("wpLon").value = parts[1]; }
      });
      wp.onkeydown = (ev) => { if (ev.key === "Enter") wpAct("apply"); if (ev.key === "Escape") wpAct("close"); };
    },
    close() { wp.hidden = true; },
  };
  function wpAct(a) {
    const id = wp.dataset.id, index = +wp.dataset.index;
    if (a === "apply") {
      const lat = parseFloat($("wpLat").value), lon = parseFloat($("wpLon").value);
      if (!Number.isFinite(lat) || !Number.isFinite(lon) || Math.abs(lat) > 90 || Math.abs(lon) > 180) return log("err", "expected: lat, lon");
      send("route.move", { entityId: id, index, lat, lon });
    }
    if (a === "insert") {
      const route = (((scenario && scenario.entities) || []).find((x) => x.id === id) || {}).route || [];
      const p = route[index], prev = route[index - 1] || p;
      if (p) send("route.add", { entityId: id, index, lat: (prev.lat + p.lat) / 2, lon: (prev.lon + p.lon) / 2 });
    }
    if (a === "delete") send("route.remove", { entityId: id, index });
    wp.hidden = true;
  }
  wp.addEventListener("click", (ev) => { const b = ev.target.closest("button"); if (b) wpAct(b.dataset.act); });

  // ======================================================================= event log
  const EV_GROUP = { WaypointReached: "move", RouteComplete: "move", Blocked: "block", Unblocked: "block", ClockChanged: "clock" };
  const EV_CLASS = { Blocked: "ev-red", Unblocked: "ev-green", WaypointReached: "ev-blue", RouteComplete: "ev-cyan", ClockChanged: "ev-grey" };
  const evName = (type) => T("evt." + type, type);
  function evDetails(b) {
    const d = b.data || {};
    if (b.type === "Blocked") return `${T("st.blocked")}: ${d.by || d.blockedBy || "?"}`;
    if (b.type === "WaypointReached") return `${T("wp.point")} ${d.index != null ? d.index + 1 : ""}`;
    if (b.type === "ClockChanged") return `${d.state || ""} x${d.timeScale || ""}`;
    return Object.keys(d).length ? JSON.stringify(d) : "";
  }
  window.addEventListener("simspark:event", (ev) => {
    const b = ev.detail || {};
    const ent = list().find((e) => e.entityId === b.entityId);
    events.push({ time: clock.simTime != null ? hms(Math.max(0, +clock.simTime)) : "--:--:--", type: b.type, entityId: b.entityId || "", foreign: !!(ent && ent.foreign), details: evDetails(b) });
    if (events.length > 500) events.shift();
    renderEvents();
    P.events.updatePeek();
  });
  function renderEvents() {
    const type = $("evType").value, text = $("evText").value.trim().toLowerCase(), only = $("evSelOnly").checked;
    const rows = events.filter((e) => (!type || EV_GROUP[e.type] === type) && (!only || e.entityId === sel())
      && (!text || `${e.entityId} ${e.type} ${evName(e.type)} ${e.details}`.toLowerCase().includes(text)));
    $("events").tBodies[0].innerHTML = rows.slice(-200).reverse().map((e) => `<tr class="${EV_CLASS[e.type] || ""} ${e.foreign ? "ev-foreign" : e.entityId ? "ev-own" : ""}">
      <td class="ltr">${esc(e.time)}</td><td class="ltr">${esc(e.entityId)}</td><td>${esc(evName(e.type))}</td><td>${esc(e.details)}</td></tr>`).join("");
  }
  for (const id of ["evType", "evSelOnly"]) $(id).onchange = renderEvents;
  $("evText").oninput = renderEvents;
  $("evClear").onclick = () => { events.length = 0; renderEvents(); P.events.updatePeek(); };

  // ======================================================================= minimap: the 2D map moves into its panel while 3D is the main view
  const stage = document.querySelector(".stage"), mapEl = $("map");
  function placeMap() {
    if (is3d()) { if (mapEl.parentElement !== $("miniHost")) $("miniHost").appendChild(mapEl); }
    else if (mapEl.parentElement !== stage) { stage.insertBefore(mapEl, stage.firstChild); mapView.setViewMarker(null); }
    Panels.layout();
  }
  window.addEventListener("simspark:viewmode", placeMap);
  // calibration picks points on the main 2D map
  $("calibPick").addEventListener("click", () => { if (is3d()) toggle3D(false); }, true);

  // ======================================================================= scenario name (for the peek)
  $("load").addEventListener("click", () => { currentScenario = $("files").value; P.scenario.updatePeek(); });
  $("save").addEventListener("click", () => { currentScenario = $("saveName").value; P.scenario.updatePeek(); });

  // ======================================================================= run bar
  window.addEventListener("simspark:clock", (ev) => {
    clock = ev.detail || {};
    $("pbTime").textContent = clock.simTime != null ? hms(Math.max(0, +clock.simTime)) : "--:--:--";
    $("pbState").textContent = clock.state ? T("state." + clock.state, clock.state) : "-";
    $("pbState").className = "pb-state " + (clock.state === "Running" ? "running" : clock.state === "Paused" ? "paused" : "");
    document.querySelector(".pb-play").classList.toggle("active", clock.state === "Running");
    const rate = $("pbRate");
    if (clock.timeScale && document.activeElement !== rate) {
      const v = String(+clock.timeScale);
      if (![...rate.options].some((o) => o.value === v)) rate.add(new Option("x" + v, v));
      rate.value = v;
    }
  });
  $("pbRate").onchange = (e) => send("clock.setTimeScale", { timeScale: +e.target.value });

  // ======================================================================= state -> panels
  function refreshSelected() {
    $("selInfo").innerHTML = info(selState());
    P.entities.updatePeek();
    P.selected.updatePeek();
  }
  window.addEventListener("simspark:state", refreshSelected);
  window.addEventListener("simspark:select", () => { refreshSelected(); cardClosedFor = null; renderEvents(); });
  (function frame() { requestAnimationFrame(frame); placeCard(); })();

  // ======================================================================= language and display
  const gen = $("gen");
  window.addEventListener("simspark:lang", () => {
    $("langLabel").textContent = I18N.lang === "he" ? "EN" : "עב";
    if (gen.dataset.raw) gen.textContent = T("gen." + gen.dataset.raw, gen.dataset.raw);
    refreshSelected();
    card._html = null;
    renderEvents();
  });
  $("langBtn").onclick = () => { I18N.setLang(I18N.lang === "he" ? "en" : "he"); window.dispatchEvent(new CustomEvent("simspark:layoutchange")); };

  const root = document.documentElement;
  function display(save) {
    const blur = $("blurToggle").checked, op = +$("opacityRange").value / 100;
    root.style.setProperty("--glass-blur", blur ? "var(--glass-blur-on)" : "0px");
    root.style.setProperty("--glass-alpha", String(op));
    if (save) window.dispatchEvent(new CustomEvent("simspark:layoutchange"));
  }
  $("blurToggle").onchange = () => display(true);
  $("cardToggle").onchange = () => display(true);
  $("opacityRange").oninput = () => display(true);

  window.Shell = {
    get ws() { return ws; },
    setWorkspace,
    getDisplay: () => ({ blur: $("blurToggle").checked, op: +$("opacityRange").value / 100, card: $("cardToggle").checked, lang: I18N.lang }),
    setDisplay: (d) => {
      if (!d) return;
      $("blurToggle").checked = !!d.blur;
      if (d.card != null) $("cardToggle").checked = !!d.card;
      if (Number.isFinite(d.op)) $("opacityRange").value = Math.round(Math.max(0.55, Math.min(1, d.op)) * 100);
      if (d.lang && d.lang !== I18N.lang) I18N.setLang(d.lang);
      display(false);
    },
  };

  I18N.apply();
  display(false);
  setWorkspace(ws);
  placeMap();
})();
