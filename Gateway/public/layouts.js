"use strict";
// Saved layouts (step 5.2): the arrangement of the page - workspace, panels (state, edge, place,
// size, order, z) and display settings - kept per user on the gateway (GET/PUT /api/layouts).
// The current arrangement is saved automatically as "last" and restored on the next visit;
// named layouts are saved, loaded, renamed and deleted from Settings. "Default" rebuilds the
// arrangement the page starts with.

(function () {
  const $ = (id) => document.getElementById(id);
  const t = (k, f) => I18N.t(k, f);
  let doc = { layouts: {}, last: null };
  let saveTimer = null, ready = false;
  const DEFAULT = capture(); // the arrangement built by the code, before anything is restored

  function capture() {
    const s = document.querySelector(".stage").getBoundingClientRect();
    return { version: 1, ws: Shell.ws, display: Shell.getDisplay(), panels: Panels.capture(), screen: { w: Math.round(s.width), h: Math.round(s.height) }, at: new Date().toISOString() };
  }

  function apply(layout) {
    if (!layout) return;
    Shell.setDisplay(layout.display);
    Panels.restore(layout.panels);
    if (layout.ws) Shell.setWorkspace(layout.ws);
    listPanels();
  }

  async function put() {
    try {
      const r = await fetch("/api/layouts", { method: "PUT", headers: { "Content-Type": "application/json" }, body: JSON.stringify(doc) });
      if (!r.ok) throw new Error(r.status);
      return true;
    } catch (err) {
      msg(t("layouts.offline"), true);
      return false;
    }
  }

  function saveLastSoon() {
    if (!ready) return;
    clearTimeout(saveTimer);
    saveTimer = setTimeout(() => { doc.last = capture(); put(); }, 1200);
  }

  function msg(text, bad) {
    const el = $("layoutMsg");
    el.textContent = text || "";
    el.className = "small " + (bad ? "bad" : "dim");
  }

  function fillSelect(selectName) {
    const sel = $("layoutSel");
    sel.innerHTML = "";
    const names = Object.keys(doc.layouts).sort((a, b) => a.localeCompare(b));
    for (const n of names) sel.add(new Option(n, n));
    if (selectName && names.includes(selectName)) sel.value = selectName;
    $("layoutLoad").disabled = $("layoutSave").disabled = $("layoutRename").disabled = $("layoutDelete").disabled = names.length === 0;
  }

  // ---- show / hide panels
  function listPanels() {
    const box = $("panelList");
    box.innerHTML = "";
    for (const p of Panels.all()) {
      const label = document.createElement("label");
      label.className = "chk";
      const cb = document.createElement("input");
      cb.type = "checkbox";
      cb.checked = p.visible;
      cb.onchange = () => { p.visible = cb.checked; Panels.layout(); saveLastSoon(); };
      label.append(cb, " ", p.titleText && p.id === "workspace" ? t("panel.workspace") : t(p.titleKey, p.id));
      box.appendChild(label);
    }
  }

  // ---- buttons
  $("layoutSaveAs").onclick = async () => {
    const name = $("layoutName").value.trim();
    if (!name) return msg(t("layouts.needName"), true);
    doc.layouts[name] = capture();
    if (await put()) { fillSelect(name); $("layoutName").value = ""; msg(`${name}: ${t("layouts.saved")}`); }
  };
  $("layoutSave").onclick = async () => {
    const name = $("layoutSel").value;
    if (!name) return msg(t("layouts.pick"), true);
    doc.layouts[name] = capture();
    if (await put()) msg(`${name}: ${t("layouts.saved")}`);
  };
  $("layoutLoad").onclick = () => {
    const name = $("layoutSel").value;
    if (!doc.layouts[name]) return msg(t("layouts.pick"), true);
    apply(doc.layouts[name]);
    msg(`${name}: ${t("layouts.loaded")}`);
    saveLastSoon();
  };
  $("layoutRename").onclick = async () => {
    const from = $("layoutSel").value, to = $("layoutName").value.trim();
    if (!doc.layouts[from]) return msg(t("layouts.pick"), true);
    if (!to) return msg(t("layouts.needName"), true);
    doc.layouts[to] = doc.layouts[from];
    if (to !== from) delete doc.layouts[from];
    if (await put()) { fillSelect(to); $("layoutName").value = ""; msg(`${from} → ${to}`); }
  };
  $("layoutDelete").onclick = async () => {
    const name = $("layoutSel").value;
    if (!doc.layouts[name]) return msg(t("layouts.pick"), true);
    delete doc.layouts[name];
    if (await put()) { fillSelect(); msg(`${name}: ${t("layouts.deleted")}`); }
  };
  $("layoutDefault").onclick = () => { apply(DEFAULT); saveLastSoon(); msg(t("layouts.default")); };

  // any change of the arrangement is saved as "last"
  Panels.onChange(saveLastSoon);
  window.addEventListener("simspark:layoutchange", saveLastSoon);
  window.addEventListener("simspark:lang", listPanels);

  (async () => {
    try {
      const r = await fetch("/api/layouts", { cache: "no-cache" });
      if (r.ok) doc = await r.json();
      doc.layouts = doc.layouts || {};
    } catch (err) { /* offline: defaults */ }
    fillSelect();
    if (doc.last) apply(doc.last); else listPanels();
    ready = true;
  })();

  window.Layouts = { capture, apply, get doc() { return doc; } };
})();
