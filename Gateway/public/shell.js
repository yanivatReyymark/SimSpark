"use strict";
// UI shell (step 5.1): workspaces, the interim workspace panel, the persistent run bar, language
// and display settings. Uses the page's existing state and commands (app.js); no simulation logic.

(function () {
  const $ = (id) => document.getElementById(id);
  const WS_ICON = { scenario: "#i-scenario", entities: "#i-entities", plans: "#i-plans", run: "#i-run", analysis: "#i-analysis", settings: "#i-settings" };
  let ws = "scenario";
  try { ws = localStorage.getItem("simspark.ws") || "scenario"; } catch (e) { /* storage off */ }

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
    $("wsTitle").textContent = I18N.t("ws." + ws);
    $("wsIcon").setAttribute("href", WS_ICON[ws]);
    $("wsPanel").classList.remove("collapsed");
  }
  document.querySelectorAll("#workspaces button").forEach((b) => (b.onclick = () => setWorkspace(b.dataset.ws)));
  $("wsCollapse").onclick = () => $("wsPanel").classList.toggle("collapsed");
  $("wsPanel").querySelector(".panel-head").addEventListener("dblclick", () => $("wsPanel").classList.toggle("collapsed"));

  // ---- run bar
  const pad = (n) => String(Math.floor(n)).padStart(2, "0");
  const hms = (s) => `${pad(s / 3600)}:${pad((s % 3600) / 60)}:${pad(s % 60)}`;
  let clock = {};
  window.addEventListener("simspark:clock", (ev) => {
    clock = ev.detail || {};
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
    if (save) try { localStorage.setItem("simspark.display", JSON.stringify({ blur, op })); } catch (e) { /* storage off */ }
  }
  try {
    const d = JSON.parse(localStorage.getItem("simspark.display") || "null");
    if (d) { $("blurToggle").checked = !!d.blur; $("opacityRange").value = Math.round(d.op * 100); }
  } catch (e) { /* ignore */ }
  $("blurToggle").onchange = () => display(true);
  $("opacityRange").oninput = () => display(true);
  display(false);

  I18N.apply();
  setWorkspace(ws);
})();
