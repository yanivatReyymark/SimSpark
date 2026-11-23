"use strict";
// UI shell (step 5.1): workspaces, the interim workspace panel, the persistent run bar, language
// and display settings. Uses the page's existing state and commands (app.js); no simulation logic.

(function () {
  const $ = (id) => document.getElementById(id);
  const WS_ICON = { scenario: "#i-scenario", entities: "#i-entities", plans: "#i-plans", run: "#i-run", analysis: "#i-analysis", settings: "#i-settings" };
  let ws = "scenario";
  try { ws = localStorage.getItem("simspark.ws") || "scenario"; } catch (e) { /* storage off */ }

  // ---- panels (step 5.2)
  const esc = (v) => String(v == null ? "" : v).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
  const entityList = () => (typeof entities !== "undefined" ? Object.values(entities) : []);
  const wsPanel = Panels.add($("wsPanel"), {
    edge: "left", minH: 200,
    peek: () => {
      const c = window.__lastClock || {};
      return `<div class="peek-line"><b>${esc(I18N.t("ws." + ws))}</b></div>
        <div class="peek-line dim">${esc(I18N.t("top.generator"))}: ${esc($("gen").textContent)} · ${esc(I18N.t("state." + c.state, c.state || "-"))}</div>`;
    },
  });
  const entPanel = Panels.add($("entitiesPanel"), {
    edge: "right", minH: 140,
    peek: () => {
      const list = entityList();
      const sel = typeof selected !== "undefined" ? selected : null;
      const s0 = list.find((e) => e.entityId === sel && !e.foreign);
      const blocked = list.filter((e) => e.motion && e.motion.blocked).length;
      const foreign = list.filter((e) => e.foreign).length;
      return `<div class="peek-line"><span class="dim">${esc(I18N.t("peek.selected"))}:</span> <b class="ltr">${esc(sel || "-")}</b>${s0 ? ` <span class="dim ltr">${(+s0.speedMps || 0).toFixed(1)} m/s</span>` : ""}</div>
        <div class="peek-line dim">${list.length - foreign} ${esc(I18N.t("peek.entities"))}${foreign ? ` · ${foreign} ${esc(I18N.t("peek.foreign"))}` : ""}${blocked ? ` · <span class="bad">${blocked} ${esc(I18N.t("peek.blocked"))}</span>` : ""}</div>`;
    },
  });
  window.addEventListener("simspark:state", () => { wsPanel.updatePeek(); entPanel.updatePeek(); });

  // ---- workspaces: change the tools shown, never the view
  function setWorkspace(name) {
    if (!WS_ICON[name]) name = "scenario";
    ws = name;
    try { localStorage.setItem("simspark.ws", ws); } catch (e) { /* storage off */ }
    document.querySelectorAll("#workspaces button").forEach((b) => b.classList.toggle("on", b.dataset.ws === ws));
    document.querySelectorAll("#wsBody > section").forEach((s) => {
      const list = (s.dataset.ws || "").split(/\s+/);
      s.classList.toggle("ws-off", !list.includes(ws));
    });
    wsPanel.setTitle(I18N.t("ws." + ws));
    wsPanel.setIcon(WS_ICON[ws]);
    Panels.setWorkspace(ws);
    window.dispatchEvent(new CustomEvent("simspark:layoutchange"));
  }
  document.querySelectorAll("#workspaces button").forEach((b) => (b.onclick = () => setWorkspace(b.dataset.ws)));

  // ---- run bar
  const pad = (n) => String(Math.floor(n)).padStart(2, "0");
  const hms = (s) => `${pad(s / 3600)}:${pad((s % 3600) / 60)}:${pad(s % 60)}`;
  let clock = {};
  window.addEventListener("simspark:clock", (ev) => {
    clock = ev.detail || {};
    window.__lastClock = clock;
    $("pbTime").textContent = clock.simTime != null ? hms(Math.max(0, +clock.simTime)) : "--:--:--";
    $("pbState").textContent = clock.state ? I18N.t("state." + clock.state, clock.state) : "-";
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
  $("pbFaster").onclick = () => send("clock.setTimeScale", { timeScale: Math.min(64, (+clock.timeScale || 1) * 2) });

  // ---- generator status text (app.js keeps the raw value in data-raw)
  const gen = $("gen");
  // ---- language
  function showLang() {
    $("langLabel").textContent = I18N.lang === "he" ? "EN" : "עב";
    setWorkspace(ws);
    if (gen.dataset.raw) gen.textContent = I18N.t("gen." + gen.dataset.raw, gen.dataset.raw);
  }
  $("langBtn").onclick = () => { I18N.setLang(I18N.lang === "he" ? "en" : "he"); };
  window.addEventListener("simspark:lang", showLang);

  // ---- display settings (kept per browser until layouts arrive in step 5.2)
  const root = document.documentElement;
  function display(save) {
    const blur = $("blurToggle").checked, op = +$("opacityRange").value / 100;
    root.style.setProperty("--glass-blur", blur ? "var(--glass-blur-on)" : "0px");
    root.style.setProperty("--glass-alpha", String(op));
    if (save) {
      try { localStorage.setItem("simspark.display", JSON.stringify({ blur, op })); } catch (e) { /* storage off */ }
      window.dispatchEvent(new CustomEvent("simspark:layoutchange"));
    }
  }
  try {
    const d = JSON.parse(localStorage.getItem("simspark.display") || "null");
    if (d) { $("blurToggle").checked = !!d.blur; $("opacityRange").value = Math.round(d.op * 100); }
  } catch (e) { /* ignore */ }
  $("blurToggle").onchange = () => display(true);
  $("opacityRange").oninput = () => display(true);
  display(false);

  // ---- what layouts.js needs
  window.Shell = {
    get ws() { return ws; },
    setWorkspace,
    getDisplay: () => ({ blur: $("blurToggle").checked, op: +$("opacityRange").value / 100 }),
    setDisplay: (d) => {
      if (!d) return;
      $("blurToggle").checked = !!d.blur;
      if (Number.isFinite(d.op)) $("opacityRange").value = Math.round(Math.max(0.55, Math.min(1, d.op)) * 100);
      display(false);
    },
  };

  I18N.apply();
  setWorkspace(ws);
})();
