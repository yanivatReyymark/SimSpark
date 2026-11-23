"use strict";
// Universal panel system (step 5.2): every auxiliary window of the page is a Panel with
//   mode:      collapsed (header only, as a handle) | peek (header + summary) | full
//   placement: docked to the left / right / bottom edge of the stage | floating
// Docked panels are laid out by the dock manager (stacked in a column, or side by side at the
// bottom on both sides of the run bar); floating panels are dragged and resized freely.
// The panel's content element is never rebuilt, so its state (selection, inputs, scroll) survives
// every transition. Layouts (all panels + workspace + display) are serialised by Panels.capture()
// and restored by Panels.restore(); layouts.js stores them per user on the gateway.

(function () {
  const CFG = {
    headH: 38,            // collapsed height (the header is the handle)
    undockPx: 28,         // drag distance before a docked panel comes loose
    dockZonePx: 70,       // how close to an edge a floating panel must be released to dock
    margin: 10,
    gap: 8,
    edgeMin: { left: 260, right: 260, bottom: 120 },
    edgeMax: { left: 640, right: 640, bottom: 420 },
    floatMin: { w: 240, h: 140 },
  };
  const EDGES = ["left", "right", "bottom"];
  const t = (k, f) => (window.I18N ? I18N.t(k, f) : f || k);

  const stage = document.querySelector(".stage");
  const preview = document.createElement("div");
  preview.className = "dock-preview";
  preview.hidden = true;
  stage.appendChild(preview);

  const panels = [];               // in dock order
  const edgeSize = { left: 380, right: 360, bottom: 210 };
  let zTop = 30;
  let workspace = "scenario";
  let onChange = () => {};

  class Panel {
    constructor(el, opts = {}) {
      this.el = el;
      this.id = el.dataset.panel;
      this.icon = el.dataset.icon || "#i-file";
      this.titleKey = el.dataset.titleKey || "";
      this.workspaces = (el.dataset.ws || "").split(/\s+/).filter(Boolean); // empty: every workspace
      this.peekFn = opts.peek || null;
      this.mode = opts.mode || "full";
      this.placement = opts.placement || "docked";
      this.edge = opts.edge || "left";
      this.weight = opts.weight || 1;
      this.rect = { x: 0.3, y: 0.15, w: 360, h: 420 }; // floating: x/y as fractions of the stage, w/h px
      this.visible = opts.visible !== false;
      this.minH = opts.minH || 160;
      this.when = opts.when || null; // extra condition (e.g. the minimap only while 3D is the main view)
      this.z = 10;
      this._build();
    }

    _build() {
      const el = this.el;
      el.classList.add("panel", "glass");
      el.removeAttribute("data-ws"); // panel-level workspaces are handled here, not by the section filter
      let head = el.querySelector(":scope > .panel-head");
      if (!head) {
        head = document.createElement("header");
        head.className = "panel-head";
        el.prepend(head);
      }
      head.innerHTML = `
        <svg class="panel-icon"><use href="${this.icon}"/></svg>
        <h2 class="panel-title"></h2>
        <span class="spacer"></span>
        <button class="icon-btn p-expand" data-i18n-title="panel.expand" title="Expand"><svg><use href="#i-expand"/></svg></button>
        <button class="icon-btn p-float" data-i18n-title="panel.undock" title="Undock"><svg><use href="#i-float"/></svg></button>
        <button class="icon-btn p-dock" data-i18n-title="panel.dock" title="Dock"><svg><use href="#i-dock"/></svg></button>
        <button class="icon-btn p-collapse" data-i18n-title="panel.collapse" title="Collapse"><svg><use href="#i-chevron"/></svg></button>`;
      this.head = head;
      this.titleEl = head.querySelector(".panel-title");
      this.peekEl = el.querySelector(":scope > .panel-peek") || el.insertBefore(Object.assign(document.createElement("div"), { className: "panel-peek" }), head.nextSibling);
      this.body = el.querySelector(":scope > .panel-body");
      for (const dir of ["n", "s", "e", "w", "ne", "nw", "se", "sw"]) {
        const h = document.createElement("div");
        h.className = `rz rz-${dir}`;
        h.dataset.dir = dir;
        el.appendChild(h);
        h.addEventListener("pointerdown", (ev) => this._resizeStart(ev, dir));
      }
      head.querySelector(".p-expand").onclick = (ev) => { ev.stopPropagation(); this.setMode("full"); };
      head.querySelector(".p-collapse").onclick = (ev) => { ev.stopPropagation(); this.setMode(this.mode === "collapsed" ? "peek" : "collapsed"); };
      head.querySelector(".p-float").onclick = (ev) => { ev.stopPropagation(); this.undock(); };
      head.querySelector(".p-dock").onclick = (ev) => { ev.stopPropagation(); this.dock(this.edge); };
      head.addEventListener("pointerdown", (ev) => this._dragStart(ev));
      head.addEventListener("dblclick", (ev) => { if (!ev.target.closest("button")) this.setMode(this.mode === "full" ? "collapsed" : "full"); });
      el.addEventListener("pointerdown", () => this.toFront(), true);
      this.setTitle();
    }

    setTitle(text) {
      this.titleText = text || null;
      this.titleEl.textContent = this.titleText || t(this.titleKey, this.id);
    }

    setIcon(href) { this.icon = href; this.head.querySelector(".panel-icon use").setAttribute("href", href); }

    setMode(mode) {
      if (this.mode === mode) return;
      this.mode = mode;
      if (mode === "peek") this.updatePeek();
      Panels.layout();
      onChange();
    }

    updatePeek() {
      if (this.peekFn && (this.mode === "peek" || this.mode === "collapsed")) {
        const html = this.peekFn();
        if (html !== this._peekHtml) { this._peekHtml = html; this.peekEl.innerHTML = html; }
      }
    }

    undock(atClient) {
      const r = this.el.getBoundingClientRect(), s = stage.getBoundingClientRect();
      const w = Math.min(Math.max(r.width, CFG.floatMin.w), 520), h = Math.min(Math.max(r.height, 260), 560);
      const x = atClient ? atClient.x - s.left - w / 2 : r.left - s.left + 30;
      const y = atClient ? atClient.y - s.top - CFG.headH / 2 : r.top - s.top + 30;
      this.placement = "floating";
      this.rect = { x: x / s.width, y: y / s.height, w, h };
      if (this.mode === "collapsed") this.mode = "full";
      this.toFront();
      Panels.layout();
      onChange();
    }

    dock(edge, index) {
      this.placement = "docked";
      this.edge = EDGES.includes(edge) ? edge : "left";
      const i = panels.indexOf(this);
      panels.splice(i, 1);
      const same = panels.filter((p) => p.placement === "docked" && p.edge === this.edge);
      const at = index == null || index >= same.length ? panels.length : panels.indexOf(same[index]);
      panels.splice(at, 0, this);
      Panels.layout();
      onChange();
    }

    toFront() {
      if (this.placement === "floating") { this.z = ++zTop; this.el.style.zIndex = this.z; }
    }

    // ---- dragging by the header
    _dragStart(ev) {
      if (ev.button !== 0 || ev.target.closest("button, input, select")) return;
      const start = { x: ev.clientX, y: ev.clientY };
      const s = stage.getBoundingClientRect();
      const r0 = this.el.getBoundingClientRect();
      const off = { x: ev.clientX - r0.left, y: ev.clientY - r0.top };
      let dragging = this.placement === "floating";
      let zone = null;
      this.head.setPointerCapture(ev.pointerId);
      const move = (e) => {
        if (!dragging) {
          if (Math.hypot(e.clientX - start.x, e.clientY - start.y) < CFG.undockPx) return;
          dragging = true;
          this.undock({ x: e.clientX, y: e.clientY });
          const r = this.el.getBoundingClientRect();
          off.x = Math.min(r.width / 2, 140); off.y = CFG.headH / 2;
        }
        const w = this.rect.w;
        this.rect.x = (e.clientX - s.left - off.x) / s.width;
        this.rect.y = (e.clientY - s.top - off.y) / s.height;
        this._applyFloating();
        zone = Panels._zoneAt(e.clientX - s.left, e.clientY - s.top);
        Panels._showPreview(zone, this);
        void w;
      };
      const up = () => {
        this.head.removeEventListener("pointermove", move);
        this.head.removeEventListener("pointerup", up);
        this.head.removeEventListener("pointercancel", up);
        preview.hidden = true;
        if (dragging && zone) this.dock(zone.edge, zone.index);
        else if (dragging) { Panels.layout(); onChange(); }
        else if (this.mode === "collapsed") this.setMode("peek"); // a click on the handle
      };
      this.head.addEventListener("pointermove", move);
      this.head.addEventListener("pointerup", up);
      this.head.addEventListener("pointercancel", up);
    }

    // ---- resizing by the edges
    _resizeStart(ev, dir) {
      if (ev.button !== 0) return;
      ev.preventDefault(); ev.stopPropagation();
      const handle = ev.target;
      handle.setPointerCapture(ev.pointerId);
      const s = stage.getBoundingClientRect();
      const r0 = this.el.getBoundingClientRect();
      const start = { x: ev.clientX, y: ev.clientY };
      const size0 = { ...edgeSize };
      const next = this.placement === "docked" ? Panels._neighbour(this) : null;
      const w0 = { me: this.weight, next: next ? next.weight : 0 };
      const move = (e) => {
        const dx = e.clientX - start.x, dy = e.clientY - start.y;
        if (this.placement === "floating") {
          let { left, top, width, height } = { left: r0.left - s.left, top: r0.top - s.top, width: r0.width, height: r0.height };
          if (dir.includes("e")) width = r0.width + dx;
          if (dir.includes("s")) height = r0.height + dy;
          if (dir.includes("w")) { width = r0.width - dx; left = r0.left - s.left + dx; }
          if (dir.includes("n")) { height = r0.height - dy; top = r0.top - s.top + dy; }
          width = Math.max(CFG.floatMin.w, Math.min(s.width - 20, width));
          height = Math.max(CFG.floatMin.h, Math.min(s.height - 20, height));
          if (dir.includes("w")) left = r0.right - s.left - width;
          if (dir.includes("n")) top = r0.bottom - s.top - height;
          this.rect = { x: left / s.width, y: top / s.height, w: width, h: height };
          this._applyFloating();
          return;
        }
        // docked: the outer dimension is shared by the edge, the inner one splits with the neighbour
        const across = this.edge === "left" ? dx : this.edge === "right" ? -dx : -dy;
        const outerDir = this.edge === "left" ? "e" : this.edge === "right" ? "w" : "n";
        if (dir === outerDir) {
          edgeSize[this.edge] = Math.max(CFG.edgeMin[this.edge], Math.min(CFG.edgeMax[this.edge], size0[this.edge] + across));
        } else if (next) {
          const along = this.edge === "bottom" ? dx : dy;
          const total = w0.me + w0.next;
          const px = this.edge === "bottom" ? r0.width : r0.height;
          const meW = Math.max(0.15, Math.min(total - 0.15, w0.me + (along / Math.max(px, 1)) * w0.me));
          this.weight = meW; next.weight = total - meW;
        }
        Panels.layout();
      };
      const up = () => {
        handle.removeEventListener("pointermove", move);
        handle.removeEventListener("pointerup", up);
        onChange();
      };
      handle.addEventListener("pointermove", move);
      handle.addEventListener("pointerup", up);
    }

    _applyFloating() {
      const s = stage.getBoundingClientRect();
      const h = this.mode === "full" ? this.rect.h : this.mode === "peek" ? this._peekHeight() : CFG.headH;
      // keep the header reachable: never entirely outside the stage
      let x = this.rect.x * s.width, y = this.rect.y * s.height;
      x = Math.max(-this.rect.w + 90, Math.min(s.width - 90, x));
      y = Math.max(0, Math.min(s.height - CFG.headH, y));
      Object.assign(this.el.style, { left: x + "px", top: y + "px", width: this.rect.w + "px", height: h + "px", right: "", bottom: "", zIndex: this.z });
    }

    _peekHeight() {
      return CFG.headH + Math.min(170, Math.max(36, this.peekEl.scrollHeight + 12));
    }

    _place(x, y, w, h) {
      Object.assign(this.el.style, { left: x + "px", top: y + "px", width: w + "px", height: h + "px", right: "", bottom: "", zIndex: 8 });
    }

    _classes() {
      const el = this.el;
      el.dataset.mode = this.mode;
      el.dataset.placement = this.placement;
      el.dataset.edge = this.edge;
      el.hidden = !this.isShown();
    }

    isShown() { return this.visible && (!this.when || this.when()) && (this.workspaces.length === 0 || this.workspaces.includes(workspace)); }
  }

  const Panels = {
    CFG,
    add(el, opts) { const p = new Panel(el, opts); panels.push(p); return p; },
    get(id) { return panels.find((p) => p.id === id); },
    all() { return panels.slice(); },
    onChange(fn) { onChange = fn; },

    setWorkspace(ws) { workspace = ws; Panels.layout(); },

    /** Place every panel: docked ones by edge, floating ones where they are. */
    layout() {
      const s = stage.getBoundingClientRect();
      const W = s.width, H = s.height, m = CFG.margin, g = CFG.gap;
      const playbar = document.getElementById("playbar");
      const pb = playbar ? playbar.getBoundingClientRect() : null;
      const pbLeft = pb ? pb.left - s.left : W / 2, pbRight = pb ? pb.right - s.left : W / 2;
      for (const p of panels) p._classes();
      const shown = (edge) => panels.filter((p) => p.isShown() && p.placement === "docked" && p.edge === edge);
      const bottoms = shown("bottom");
      const bottomH = bottoms.length ? Math.min(edgeSize.bottom, H * 0.5) : 0;
      const colBottom = bottoms.length ? H - m - bottomH - g : H - m;

      // columns
      for (const edge of ["left", "right"]) {
        const list = shown(edge);
        if (!list.length) continue;
        const w = Math.min(edgeSize[edge], W * 0.45);
        const x = edge === "left" ? m : W - m - w;
        let avail = colBottom - m - g * (list.length - 1);
        const fixed = list.map((p) => (p.mode === "collapsed" ? CFG.headH : p.mode === "peek" ? p._peekHeight() : 0));
        avail -= fixed.reduce((a, b) => a + b, 0);
        const fulls = list.filter((p) => p.mode === "full");
        const wsum = fulls.reduce((a, p) => a + p.weight, 0) || 1;
        let y = m;
        list.forEach((p, i) => {
          const h = p.mode === "full" ? Math.max(CFG.headH + 40, (avail * p.weight) / wsum) : fixed[i];
          p._place(x, y, w, h);
          y += h + g;
        });
      }

      // bottom: two regions, left and right of the run bar; panels alternate between them
      if (bottoms.length) {
        const regions = [
          { x0: m, x1: pbLeft - g, list: [] },            // the columns end above the bottom row
          { x0: pbRight + g, x1: W - m, list: [] },
        ];
        bottoms.forEach((p, i) => regions[i % 2].list.push(p));
        for (const r of regions) {
          if (!r.list.length) continue;
          const width = Math.max(120, r.x1 - r.x0);
          const wsum = r.list.reduce((a, p) => a + p.weight, 0) || 1;
          let x = r.x0;
          for (const p of r.list) {
            const w = (width - g * (r.list.length - 1)) * (p.weight / wsum);
            const h = p.mode === "full" ? bottomH : p.mode === "peek" ? Math.min(bottomH, p._peekHeight()) : CFG.headH;
            p._place(x, H - m - h, w, h);
            x += w + g;
          }
        }
      }

      // free space for the toolbars that float over the view
      const colW = (edge) => (shown(edge).length ? Math.min(edgeSize[edge], W * 0.45) + m : 0);
      stage.style.setProperty("--dock-left", colW("left") + "px");
      stage.style.setProperty("--dock-right", colW("right") + "px");
      stage.style.setProperty("--dock-bottom", (bottoms.length ? bottomH + m : 0) + "px");

      for (const p of panels) if (p.isShown() && p.placement === "floating") p._applyFloating();
      for (const p of panels) p.updatePeek();
      window.dispatchEvent(new CustomEvent("simspark:panels"));
    },

    _neighbour(p) {
      const list = panels.filter((q) => q.isShown() && q.placement === "docked" && q.edge === p.edge && q.mode === "full");
      const i = list.indexOf(p);
      return i >= 0 && i < list.length - 1 ? list[i + 1] : null;
    },

    /** Docking zone under a point of the stage, with the index in that edge's order. */
    _zoneAt(x, y) {
      const s = stage.getBoundingClientRect(), z = CFG.dockZonePx;
      let edge = null;
      if (x < z) edge = "left";
      else if (x > s.width - z) edge = "right";
      else if (y > s.height - z) edge = "bottom";
      if (!edge) return null;
      const list = panels.filter((p) => p.isShown() && p.placement === "docked" && p.edge === edge);
      let index = list.length;
      for (let i = 0; i < list.length; i++) {
        const r = list[i].el.getBoundingClientRect();
        const mid = edge === "bottom" ? r.left - s.left + r.width / 2 : r.top - s.top + r.height / 2;
        if ((edge === "bottom" ? x : y) < mid) { index = i; break; }
      }
      return { edge, index };
    },

    _showPreview(zone) {
      if (!zone) { preview.hidden = true; return; }
      const s = stage.getBoundingClientRect(), m = CFG.margin;
      const w = Math.min(edgeSize[zone.edge === "bottom" ? "left" : zone.edge], s.width * 0.45);
      const box = zone.edge === "left" ? { left: m, top: m, width: w, height: s.height - 2 * m }
        : zone.edge === "right" ? { left: s.width - m - w, top: m, width: w, height: s.height - 2 * m }
        : { left: m, top: s.height - m - edgeSize.bottom, width: s.width - 2 * m, height: edgeSize.bottom };
      Object.assign(preview.style, { left: box.left + "px", top: box.top + "px", width: box.width + "px", height: box.height + "px" });
      preview.hidden = false;
    },

    /** Everything needed to rebuild the arrangement (positions relative to the stage). */
    capture() {
      return {
        version: 1,
        edges: { ...edgeSize },
        panels: panels.map((p) => ({ id: p.id, mode: p.mode, placement: p.placement, edge: p.edge, weight: +p.weight.toFixed(3), visible: p.visible, rect: { ...p.rect }, z: p.z })),
      };
    },

    restore(state) {
      if (!state || !Array.isArray(state.panels)) return;
      for (const e of EDGES) if (state.edges && Number.isFinite(state.edges[e])) edgeSize[e] = Math.max(CFG.edgeMin[e], Math.min(CFG.edgeMax[e], state.edges[e]));
      const order = [];
      for (const ps of state.panels) {
        const p = Panels.get(ps.id);
        if (!p) continue; // a panel that no longer exists
        p.mode = ["collapsed", "peek", "full"].includes(ps.mode) ? ps.mode : "full";
        p.placement = ps.placement === "floating" ? "floating" : "docked";
        p.edge = EDGES.includes(ps.edge) ? ps.edge : p.edge;
        p.weight = Number.isFinite(ps.weight) && ps.weight > 0 ? ps.weight : 1;
        p.visible = ps.visible !== false;
        if (ps.rect && Number.isFinite(ps.rect.x)) {
          // validate against the current screen: fractions stay inside, sizes shrink to fit
          const s = stage.getBoundingClientRect();
          p.rect = {
            x: Math.max(0, Math.min(0.9, ps.rect.x)), y: Math.max(0, Math.min(0.9, ps.rect.y)),
            w: Math.max(CFG.floatMin.w, Math.min(s.width - 20, ps.rect.w || 360)), h: Math.max(CFG.floatMin.h, Math.min(s.height - 20, ps.rect.h || 400)),
          };
        }
        p.z = Number.isFinite(ps.z) ? ps.z : p.z;
        zTop = Math.max(zTop, p.z);
        order.push(p);
      }
      for (const p of panels) if (!order.includes(p)) order.push(p); // new panels keep their default
      panels.splice(0, panels.length, ...order);
      Panels.layout();
    },
  };

  new ResizeObserver(() => Panels.layout()).observe(stage);
  window.addEventListener("simspark:lang", () => { for (const p of panels) p.setTitle(p.titleText); Panels.layout(); });
  window.Panels = Panels;
})();
