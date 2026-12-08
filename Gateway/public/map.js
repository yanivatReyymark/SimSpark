"use strict";
// 2D map for the scenario page: orthophoto tiles, live entities, routes, route editing and
// georeference calibration. No libraries; one <canvas>.
//
// Coordinates: image pixels (full resolution, y down) <-> local E/N metres around the
// scenario origin (map.affine) <-> WGS-84 lat/lon (local tangent plane, as in Unreal).

(function () {
  const WGS_A = 6378137.0;
  const WGS_F = 1 / 298.257223563;
  const WGS_E2 = WGS_F * (2 - WGS_F);
  const DEG = Math.PI / 180;
  const PICK_PX = 12;

  class GeoFrame {
    constructor(origin) {
      this.lat0 = origin.lat;
      this.lon0 = origin.lon;
      const s = Math.sin(this.lat0 * DEG);
      const w = 1 - WGS_E2 * s * s;
      this.mRadius = (WGS_A * (1 - WGS_E2)) / Math.pow(w, 1.5); // meridian
      this.nRadius = WGS_A / Math.sqrt(w); // prime vertical
      this.cosLat = Math.cos(this.lat0 * DEG);
    }
    toEN(lat, lon) {
      return { e: (lon - this.lon0) * DEG * this.nRadius * this.cosLat, n: (lat - this.lat0) * DEG * this.mRadius };
    }
    toLatLon(e, n) {
      return { lat: this.lat0 + n / this.mRadius / DEG, lon: this.lon0 + e / (this.nRadius * this.cosLat) / DEG };
    }
  }

  class MapView {
    /**
     * options: { onAddPoint(lat,lon), onMovePoint(entityId,index,lat,lon), onRemovePoint(entityId,index),
     *            onSelect(entityId), onCalibrationChange(points), canEdit() }
     */
    constructor(container, options) {
      this.container = container;
      this.opt = options;
      this.canvas = document.createElement("canvas");
      this.canvas.className = "map-canvas";
      container.appendChild(this.canvas);
      this.ctx = this.canvas.getContext("2d");
      this.tip = document.createElement("div");
      this.tip.className = "map-tip";
      this.tip.hidden = true;
      container.appendChild(this.tip);

      this.map = null;
      this.tiles = new Map();
      this.view = { cx: 0, cy: 0, scale: 0.1 }; // screen px per image px
      this.entities = [];
      this.scenario = null;
      this.selected = null;
      this.mode = "pan"; // pan | add | calibrate
      this.follow = false;
      this.hover = null; // { kind: 'wp'|'entity', entityId, index }
      this.drag = null;
      this.calibration = [];
      this.dirty = true;

      new ResizeObserver(() => this._resize()).observe(container);
      this._bindInput();
      const loop = () => {
        if (this.dirty) this._draw();
        requestAnimationFrame(loop);
      };
      requestAnimationFrame(loop);
    }

    // ---- data

    setMap(map) {
      this.map = map;
      this.frame = new GeoFrame(map.origin);
      this._setAffine(map.affine);
      this.tiles.clear();
      this._resize();
      this.fit();
    }

    _setAffine(affine) {
      this.affine = affine.slice();
      const [a, b, c, d, e, f] = this.affine;
      const det = a * e - b * d;
      this.inverse = { a: e / det, b: -b / det, d: -d / det, e: a / det, c, f };
      this.dirty = true;
    }

    setState(entities) {
      this.entities = entities || [];
      if (this.follow && this.selected) {
        const ent = this.entities.find((x) => x.entityId === this.selected);
        if (ent) {
          const p = this.geoToPixel(ent.lat, ent.lon);
          this.view.cx = p.x;
          this.view.cy = p.y;
        }
      }
      this.dirty = true;
    }

    setScenario(doc) {
      this.scenario = doc;
      this._pendingRoute = null;
      this.dirty = true;
    }

    setSelected(id) {
      this.selected = id;
      this.dirty = true;
    }

    setMode(mode) {
      this.mode = mode;
      this.canvas.style.cursor = mode === "pan" ? "grab" : "crosshair";
      this.dirty = true;
    }

    setFollow(on) {
      this.follow = on;
      this.setState(this.entities);
    }

    // ---- coordinate transforms

    pixelToEN(x, y) {
      const [a, b, c, d, e, f] = this.affine;
      return { e: a * x + b * y + c, n: d * x + e * y + f };
    }

    enToPixel(E, N) {
      const i = this.inverse;
      const de = E - i.c, dn = N - i.f;
      return { x: i.a * de + i.b * dn, y: i.d * de + i.e * dn };
    }

    geoToPixel(lat, lon) {
      const en = this.frame.toEN(lat, lon);
      return this.enToPixel(en.e, en.n);
    }

    pixelToGeo(x, y) {
      const en = this.pixelToEN(x, y);
      return this.frame.toLatLon(en.e, en.n);
    }

    toScreen(p) {
      return { x: (p.x - this.view.cx) * this.view.scale + this.w / 2, y: (p.y - this.view.cy) * this.view.scale + this.h / 2 };
    }

    toImage(sx, sy) {
      return { x: (sx - this.w / 2) / this.view.scale + this.view.cx, y: (sy - this.h / 2) / this.view.scale + this.view.cy };
    }

    /** The 3D camera on this map (minimap): { cam:{lat,lon}, target:{lat,lon}, fovDeg } or null. */
    setViewMarker(m) {
      this.viewMarker = m;
      this.dirty = true;
    }

    /** Screen position (client coordinates) of a geographic point, or null when off the map. */
    screenOf(lat, lon) {
      if (!this.map || !this.frame) return null;
      const s = this.toScreen(this.geoToPixel(lat, lon));
      if (s.x < 0 || s.y < 0 || s.x > this.w || s.y > this.h) return null;
      const r = this.canvas.getBoundingClientRect();
      return { x: r.left + s.x, y: r.top + s.y };
    }

    _drawViewMarker() {
      const m = this.viewMarker;
      if (m && m.cam && Array.isArray(m.footprint) && m.footprint.length === 4) return this._drawFootprint(m);
      if (!m || !m.cam || !m.target) return;
      const ctx = this.ctx;
      const c = this.toScreen(this.geoToPixel(m.cam.lat, m.cam.lon));
      const t = this.toScreen(this.geoToPixel(m.target.lat, m.target.lon));
      const ang = Math.atan2(t.y - c.y, t.x - c.x), half = ((m.fovDeg || 65) / 2) * Math.PI / 180;
      const len = Math.max(30, Math.hypot(t.x - c.x, t.y - c.y));
      ctx.save();
      ctx.fillStyle = "rgba(255,255,255,0.12)";
      ctx.strokeStyle = "rgba(255,255,255,0.9)";
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      ctx.moveTo(c.x, c.y);
      ctx.lineTo(c.x + Math.cos(ang - half) * len, c.y + Math.sin(ang - half) * len);
      ctx.lineTo(c.x + Math.cos(ang + half) * len, c.y + Math.sin(ang + half) * len);
      ctx.closePath();
      ctx.fill();
      ctx.stroke();
      ctx.beginPath();
      ctx.arc(c.x, c.y, 4, 0, Math.PI * 2);
      ctx.fillStyle = "#fff";
      ctx.fill();
      ctx.restore();
    }

    /** Camera position and what it sees on the ground (trapezoid: near left, near right, far right, far left). */
    _drawFootprint(m) {
      const ctx = this.ctx;
      const c = this.toScreen(this.geoToPixel(m.cam.lat, m.cam.lon));
      const q = m.footprint.map((g) => this.toScreen(this.geoToPixel(g.lat, g.lon)));
      ctx.save();
      ctx.beginPath();
      q.forEach((p, i) => (i ? ctx.lineTo(p.x, p.y) : ctx.moveTo(p.x, p.y)));
      ctx.closePath();
      ctx.fillStyle = "rgba(255,255,255,0.14)";
      ctx.fill();
      ctx.strokeStyle = "rgba(255,255,255,0.95)";
      ctx.lineWidth = 1.5;
      ctx.stroke();
      // sight lines from the camera to the near corners
      ctx.setLineDash([4, 4]);
      ctx.strokeStyle = "rgba(255,255,255,0.6)";
      ctx.beginPath();
      ctx.moveTo(q[0].x, q[0].y); ctx.lineTo(c.x, c.y); ctx.lineTo(q[1].x, q[1].y);
      ctx.stroke();
      ctx.setLineDash([]);
      ctx.beginPath();
      ctx.arc(c.x, c.y, 5, 0, Math.PI * 2);
      ctx.fillStyle = "#fff";
      ctx.fill();
      ctx.strokeStyle = "#000";
      ctx.lineWidth = 1;
      ctx.stroke();
      ctx.restore();
    }

    fit() {
      if (!this.map || !this.w) return;
      this.view.cx = this.map.width / 2;
      this.view.cy = this.map.height / 2;
      this.view.scale = Math.min(this.w / this.map.width, this.h / this.map.height);
      this.dirty = true;
    }

    centerOn(lat, lon, metres = 60) {
      const p = this.geoToPixel(lat, lon);
      this.view.cx = p.x;
      this.view.cy = p.y;
      const mPerPx = Math.hypot(this.affine[0], this.affine[3]);
      this.view.scale = Math.min(this.w, this.h) / (metres / mPerPx);
      this.dirty = true;
    }

    // ---- calibration (similarity fit: image pixels -> E/N)

    addCalibrationPoint(pixel, lat, lon, label) {
      const en = this.frame.toEN(lat, lon);
      this.calibration.push({ x: pixel.x, y: pixel.y, e: en.e, n: en.n, lat, lon, label: label || "" });
      this.dirty = true;
      if (this.opt.onCalibrationChange) this.opt.onCalibrationChange(this.calibration, this.fitCalibration());
    }

    removeCalibrationPoint(index) {
      this.calibration.splice(index, 1);
      this.dirty = true;
      if (this.opt.onCalibrationChange) this.opt.onCalibrationChange(this.calibration, this.fitCalibration());
    }

    clearCalibration() {
      this.calibration = [];
      this.dirty = true;
      if (this.opt.onCalibrationChange) this.opt.onCalibrationChange(this.calibration, null);
    }

    /** Least-squares similarity (scale, rotation, shift). Needs 2+ points. Returns { affine, rmsM } or null. */
    fitCalibration() {
      const pts = this.calibration;
      if (pts.length < 2) return null;
      // z_w = m * z_i + t with z_i = x - i*y (image y down -> math y up), z_w = e + i*n
      let mx = 0, my = 0, me = 0, mn = 0;
      for (const p of pts) { mx += p.x; my += -p.y; me += p.e; mn += p.n; }
      mx /= pts.length; my /= pts.length; me /= pts.length; mn /= pts.length;
      let sr = 0, si = 0, ss = 0;
      for (const p of pts) {
        const xi = p.x - mx, yi = -p.y - my, xw = p.e - me, yw = p.n - mn;
        sr += xi * xw + yi * yw; // Re( conj(zi) * zw )
        si += xi * yw - yi * xw; // Im( conj(zi) * zw )
        ss += xi * xi + yi * yi;
      }
      let sw = 0;
      for (const p of pts) sw += (p.e - me) ** 2 + (p.n - mn) ** 2;
      if (ss === 0 || sw < 25) return null; // points must be spread out
      const p = sr / ss, q = si / ss; // m = p + i q
      // e = p*x' - q*y' + te ; n = q*x' + p*y' + tn  with x' = x, y' = -y
      const te = me - (p * mx - q * my);
      const tn = mn - (q * mx + p * my);
      const affine = [p, q, te, q, -p, tn];
      let sum = 0;
      const residuals = [];
      for (const pt of pts) {
        const e = affine[0] * pt.x + affine[1] * pt.y + affine[2];
        const n = affine[3] * pt.x + affine[4] * pt.y + affine[5];
        const r2 = (e - pt.e) ** 2 + (n - pt.n) ** 2;
        residuals.push(Math.sqrt(r2));
        sum += r2;
      }
      return { affine, residuals, rmsM: Math.sqrt(sum / pts.length), metresPerPixel: Math.hypot(p, q), rotationDeg: Math.atan2(q, p) / DEG };
    }

    applyAffine(affine) {
      this._setAffine(affine);
    }

    // ---- drawing

    _resize() {
      const r = this.container.getBoundingClientRect();
      const dpr = window.devicePixelRatio || 1;
      this.w = r.width;
      this.h = r.height;
      this.canvas.width = Math.round(r.width * dpr);
      this.canvas.height = Math.round(r.height * dpr);
      this.canvas.style.width = r.width + "px";
      this.canvas.style.height = r.height + "px";
      this.ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      if (this.map && !this._fitted) {
        this._fitted = true;
        this.fit();
      }
      this.dirty = true;
    }

    _tile(z, tx, ty) {
      const key = `${z}/${tx}_${ty}`;
      let t = this.tiles.get(key);
      if (!t) {
        t = new Image();
        t.onload = () => (this.dirty = true);
        t.src = `/maps/${this.map.id}/${key}.jpg`;
        this.tiles.set(key, t);
      }
      return t.complete && t.naturalWidth ? t : null;
    }

    _drawLevel(z) {
      const m = this.map;
      const factor = Math.pow(2, m.maxZoom - z); // image px per tile-level px
      const tileImg = m.tileSize * factor; // tile size in image px
      const tl = this.toImage(0, 0), br = this.toImage(this.w, this.h);
      const x0 = Math.max(0, Math.floor(tl.x / tileImg)), y0 = Math.max(0, Math.floor(tl.y / tileImg));
      const x1 = Math.min(Math.ceil(m.width / tileImg) - 1, Math.floor(br.x / tileImg));
      const y1 = Math.min(Math.ceil(m.height / tileImg) - 1, Math.floor(br.y / tileImg));
      for (let ty = y0; ty <= y1; ty++) {
        for (let tx = x0; tx <= x1; tx++) {
          const img = this._tile(z, tx, ty);
          if (!img) continue;
          const s = this.toScreen({ x: tx * tileImg, y: ty * tileImg });
          this.ctx.drawImage(img, s.x, s.y, img.naturalWidth * factor * this.view.scale + 0.5, img.naturalHeight * factor * this.view.scale + 0.5);
        }
      }
    }

    _draw() {
      this.dirty = false;
      const ctx = this.ctx;
      ctx.fillStyle = "#0b1016";
      ctx.fillRect(0, 0, this.w, this.h);
      if (!this.map) return;

      const dpr = window.devicePixelRatio || 1;
      const ideal = this.map.maxZoom + Math.log2(this.view.scale * dpr);
      const z = Math.max(0, Math.min(this.map.maxZoom, Math.ceil(ideal - 0.25)));
      ctx.imageSmoothingQuality = "high";
      if (z > 0) this._drawLevel(Math.max(0, z - 2)); // coarse backdrop while tiles load
      this._drawLevel(z);

      this._drawRoutes();
      this._drawEntities();
      this._drawCalibration();
      this._drawViewMarker();
      this._drawScale();
    }

    _routeOf(id) {
      if (this.drag && this.drag.entityId === id && this.drag.route) return this.drag.route;
      if (this._pendingRoute && this._pendingRoute.entityId === id) return this._pendingRoute.route;
      const ent = this.scenario && (this.scenario.entities || []).find((x) => x.id === id);
      return ent ? ent.route : [];
    }

    _drawRoutes() {
      if (!this.scenario) return;
      const ctx = this.ctx;
      const ids = (this.scenario.entities || []).map((x) => x.id);
      // others first, selected on top
      ids.sort((a, b) => (a === this.selected) - (b === this.selected));
      for (const id of ids) {
        const route = this._routeOf(id);
        if (!route.length) continue;
        const sel = id === this.selected;
        const state = this.entities.find((x) => x.entityId === id);
        const target = state && state.route && !state.route.complete ? state.route.index : -1;
        const pts = route.map((p) => this.toScreen(this.geoToPixel(p.lat, p.lon)));
        const loop = state && state.motion && state.motion.loopRoute;

        ctx.lineWidth = sel ? 3 : 2;
        ctx.strokeStyle = sel ? "rgba(255,140,0,0.95)" : "rgba(90,150,255,0.8)";
        ctx.setLineDash(sel ? [] : [6, 4]);
        ctx.beginPath();
        pts.forEach((p, i) => (i ? ctx.lineTo(p.x, p.y) : ctx.moveTo(p.x, p.y)));
        if (loop && pts.length > 2) ctx.lineTo(pts[0].x, pts[0].y);
        ctx.stroke();
        ctx.setLineDash([]);

        // line from the entity to its current target
        if (state && target >= 0 && pts[target]) {
          const e = this.toScreen(this.geoToPixel(state.lat, state.lon));
          ctx.strokeStyle = "rgba(60,230,110,0.9)";
          ctx.lineWidth = 1.5;
          ctx.setLineDash([3, 3]);
          ctx.beginPath();
          ctx.moveTo(e.x, e.y);
          ctx.lineTo(pts[target].x, pts[target].y);
          ctx.stroke();
          ctx.setLineDash([]);
        }

        pts.forEach((p, i) => {
          const hovered = this.hover && this.hover.kind === "wp" && this.hover.entityId === id && this.hover.index === i;
          const r = hovered ? 9 : sel ? 7 : 5;
          ctx.beginPath();
          ctx.arc(p.x, p.y, r, 0, Math.PI * 2);
          ctx.fillStyle = hovered ? "#ffffff" : i === target ? "#3ce66e" : sel ? "#ff8c00" : "#5a96ff";
          ctx.fill();
          ctx.lineWidth = 1.5;
          ctx.strokeStyle = "#000";
          ctx.stroke();
          // its number in the route: inside the point when selected, beside it otherwise
          ctx.textAlign = "center";
          ctx.textBaseline = "middle";
          if (sel || hovered) {
            ctx.fillStyle = "#000";
            ctx.font = "bold 10px system-ui, sans-serif";
            ctx.fillText(String(i + 1), p.x, p.y + 0.5);
          } else {
            ctx.font = "bold 10px system-ui, sans-serif";
            ctx.lineWidth = 3;
            ctx.strokeStyle = "rgba(0,0,0,0.85)";
            ctx.strokeText(String(i + 1), p.x + 9, p.y - 8);
            ctx.fillStyle = "#cfe0ff";
            ctx.fillText(String(i + 1), p.x + 9, p.y - 8);
          }
        });
      }
    }

    _drawEntities() {
      const ctx = this.ctx;
      for (const ent of this.entities) {
        if (!ent.geoValid && ent.geoValid !== undefined) continue;
        const pix = this.geoToPixel(ent.lat, ent.lon);
        const p = this.toScreen(pix);
        // screen direction of the heading: project a point 1 m ahead
        const h = ent.headingDeg * DEG;
        const en = this.frame.toEN(ent.lat, ent.lon);
        const ahead = this.toScreen(this.enToPixel(en.e + Math.sin(h), en.n + Math.cos(h)));
        const ang = Math.atan2(ahead.y - p.y, ahead.x - p.x);
        const sel = ent.entityId === this.selected;
        const blocked = ent.motion && ent.motion.blocked;

        ctx.save();
        ctx.translate(p.x, p.y);
        ctx.rotate(ang);
        ctx.beginPath();
        ctx.moveTo(13, 0);
        ctx.lineTo(-9, 8);
        ctx.lineTo(-5, 0);
        ctx.lineTo(-9, -8);
        ctx.closePath();
        // own entities orange (selected) / blue; entities of other simulators (sync bus) purple
        ctx.fillStyle = sel ? "#ffab00" : ent.foreign ? (ent.stale ? "#7a6a88" : "#c03cff") : "#4a8cff";
        ctx.fill();
        ctx.lineWidth = blocked ? 3 : 1.5;
        ctx.strokeStyle = blocked ? "#ff4040" : "#000";
        ctx.stroke();
        ctx.restore();

        const label = `${ent.entityId}${ent.foreign ? " [" + ent.ownerId + "]" : ""}${ent.speedMps > 0.05 ? "  " + ent.speedMps.toFixed(1) + " m/s" : ""}`;
        ctx.font = "12px system-ui, sans-serif";
        ctx.textAlign = "left";
        ctx.textBaseline = "middle";
        ctx.lineWidth = 3;
        ctx.strokeStyle = "rgba(0,0,0,0.8)";
        ctx.strokeText(label, p.x + 14, p.y - 12);
        ctx.fillStyle = sel ? "#ffd27a" : "#e6edf3";
        ctx.fillText(label, p.x + 14, p.y - 12);
      }
    }

    _drawCalibration() {
      if (this.mode !== "calibrate" && !this.calibration.length) return;
      const ctx = this.ctx;
      this.calibration.forEach((c, i) => {
        const p = this.toScreen(c);
        ctx.strokeStyle = "#ff3df2";
        ctx.lineWidth = 2;
        ctx.beginPath();
        ctx.moveTo(p.x - 10, p.y);
        ctx.lineTo(p.x + 10, p.y);
        ctx.moveTo(p.x, p.y - 10);
        ctx.lineTo(p.x, p.y + 10);
        ctx.stroke();
        ctx.fillStyle = "#ff3df2";
        ctx.font = "bold 12px system-ui, sans-serif";
        ctx.fillText(`C${i + 1} ${c.label}`, p.x + 8, p.y - 8);
      });
    }

    _drawScale() {
      const mPerScreenPx = Math.hypot(this.affine[0], this.affine[3]) / this.view.scale;
      const target = 120 * mPerScreenPx;
      const nice = [1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000].find((v) => v >= target) || 1000;
      const len = nice / mPerScreenPx;
      const ctx = this.ctx;
      const x = 14, y = this.h - 18;
      ctx.fillStyle = "rgba(0,0,0,0.55)";
      ctx.fillRect(x - 6, y - 16, len + 60, 26);
      ctx.strokeStyle = "#fff";
      ctx.lineWidth = 2;
      ctx.beginPath();
      ctx.moveTo(x, y - 4);
      ctx.lineTo(x, y);
      ctx.lineTo(x + len, y);
      ctx.lineTo(x + len, y - 4);
      ctx.stroke();
      ctx.fillStyle = "#fff";
      ctx.font = "12px system-ui, sans-serif";
      ctx.textBaseline = "alphabetic";
      ctx.textAlign = "left";
      ctx.fillText(`${nice} m`, x + len + 6, y);

      // north arrow (image up is not exactly north)
      const c = { x: this.w - 30, y: 34 };
      const en = this.pixelToEN(this.view.cx, this.view.cy);
      const a = this.toScreen(this.enToPixel(en.e, en.n));
      const b = this.toScreen(this.enToPixel(en.e, en.n + 10));
      const ang = Math.atan2(b.y - a.y, b.x - a.x);
      ctx.save();
      ctx.translate(c.x, c.y);
      ctx.rotate(ang + Math.PI / 2);
      ctx.fillStyle = "rgba(0,0,0,0.55)";
      ctx.beginPath();
      ctx.arc(0, 0, 20, 0, Math.PI * 2);
      ctx.fill();
      ctx.fillStyle = "#fff";
      ctx.beginPath();
      ctx.moveTo(0, -15);
      ctx.lineTo(6, 6);
      ctx.lineTo(0, 2);
      ctx.lineTo(-6, 6);
      ctx.closePath();
      ctx.fill();
      ctx.restore();
      ctx.fillStyle = "#fff";
      ctx.textAlign = "center";
      ctx.fillText("N", c.x, c.y + 32);
    }

    // ---- input

    _hit(sx, sy) {
      // waypoints of the selected entity first, then other waypoints, then entities
      const order = [];
      if (this.scenario) {
        for (const ent of this.scenario.entities || []) order.push(ent.id);
        order.sort((a, b) => (b === this.selected) - (a === this.selected));
      }
      for (const id of order) {
        const route = this._routeOf(id);
        for (let i = route.length - 1; i >= 0; i--) {
          const p = this.toScreen(this.geoToPixel(route[i].lat, route[i].lon));
          if (Math.hypot(p.x - sx, p.y - sy) <= PICK_PX) return { kind: "wp", entityId: id, index: i, point: route[i] };
        }
      }
      for (const ent of this.entities) {
        const p = this.toScreen(this.geoToPixel(ent.lat, ent.lon));
        if (Math.hypot(p.x - sx, p.y - sy) <= PICK_PX + 2) return { kind: "entity", entityId: ent.entityId };
      }
      return null;
    }

    _local(ev) {
      const r = this.canvas.getBoundingClientRect();
      return { x: ev.clientX - r.left, y: ev.clientY - r.top };
    }

    _showTip(sx, sy, html) {
      if (!html) {
        this.tip.hidden = true;
        return;
      }
      this.tip.innerHTML = html;
      this.tip.hidden = false;
      this.tip.style.left = Math.min(sx + 16, this.w - 220) + "px";
      this.tip.style.top = sy + 16 + "px";
    }

    _bindInput() {
      const c = this.canvas;
      c.style.cursor = "grab";

      c.addEventListener("wheel", (ev) => {
        ev.preventDefault();
        if (!this.map) return;
        const s = this._local(ev);
        const before = this.toImage(s.x, s.y);
        const factor = Math.exp(-ev.deltaY * 0.0015);
        const maxScale = 4, minScale = Math.min(this.w / this.map.width, this.h / this.map.height) / 4;
        this.view.scale = Math.min(maxScale, Math.max(minScale, this.view.scale * factor));
        const after = this.toImage(s.x, s.y);
        this.view.cx += before.x - after.x;
        this.view.cy += before.y - after.y;
        this.dirty = true;
      }, { passive: false });

      c.addEventListener("contextmenu", (ev) => {
        ev.preventDefault();
        const s = this._local(ev);
        const hit = this._hit(s.x, s.y);
        if (hit && hit.kind === "wp" && this.opt.canEdit()) this.opt.onWaypointMenu(hit.entityId, hit.index, hit.point);
      });

      c.addEventListener("pointerdown", (ev) => {
        if (ev.button !== 0 || !this.map) return;
        c.setPointerCapture(ev.pointerId);
        const s = this._local(ev);
        const hit = this._hit(s.x, s.y);
        this.drag = { start: s, last: s, moved: false, hit, view: { ...this.view } };
        if (this.mode !== "calibrate" && hit && hit.kind === "wp" && this.opt.canEdit()) {
          const route = this._routeOf(hit.entityId).map((p) => ({ ...p }));
          Object.assign(this.drag, { kind: "wp", entityId: hit.entityId, index: hit.index, route });
        } else {
          this.drag.kind = "pan";
          c.style.cursor = "grabbing";
        }
      });

      c.addEventListener("pointermove", (ev) => {
        const s = this._local(ev);
        const d = this.drag;
        if (d) {
          if (Math.hypot(s.x - d.start.x, s.y - d.start.y) > 4) d.moved = true;
          if (d.kind === "pan" && d.moved) {
            this.view.cx = d.view.cx - (s.x - d.start.x) / this.view.scale;
            this.view.cy = d.view.cy - (s.y - d.start.y) / this.view.scale;
            this.follow = false;
            if (this.opt.onFollowChange) this.opt.onFollowChange(false);
          } else if (d.kind === "wp" && d.moved) {
            const im = this.toImage(s.x, s.y);
            const g = this.pixelToGeo(im.x, im.y);
            d.route[d.index] = { lat: g.lat, lon: g.lon };
            this._showTip(s.x, s.y, `<b>${d.entityId}</b> WP ${d.index + 1} (moving)<br>Lat ${g.lat.toFixed(7)}<br>Lon ${g.lon.toFixed(7)}`);
          }
          this.dirty = true;
          return;
        }

        // hover
        const hit = this.map ? this._hit(s.x, s.y) : null;
        const key = hit ? `${hit.kind}/${hit.entityId}/${hit.index}` : "";
        if (key !== this._hoverKey) {
          this._hoverKey = key;
          this.hover = hit;
          this.dirty = true;
        }
        if (hit && hit.kind === "wp") {
          this._showTip(s.x, s.y, `<b>${hit.entityId}</b> WP ${hit.index + 1}<br>Lat ${hit.point.lat.toFixed(7)}<br>Lon ${hit.point.lon.toFixed(7)}`);
        } else if (hit && hit.kind === "entity") {
          const e = this.entities.find((x) => x.entityId === hit.entityId);
          this._showTip(s.x, s.y, e ? `<b>${e.entityId}</b> ${e.entityType || ""}<br>Lat ${e.lat.toFixed(7)}<br>Lon ${e.lon.toFixed(7)}<br>Alt ${e.alt.toFixed(1)} m · ${e.speedMps.toFixed(1)} m/s` : "");
        } else {
          this._showTip(0, 0, null);
        }
        if (this.map && this.opt.onCursor) {
          const im = this.toImage(s.x, s.y);
          this.opt.onCursor(this.pixelToGeo(im.x, im.y));
        }
        if (this.mode === "pan") c.style.cursor = hit ? "pointer" : "grab";
      });

      const end = (ev) => {
        const d = this.drag;
        if (!d) return;
        this.drag = null;
        c.style.cursor = this.mode === "pan" ? "grab" : "crosshair";
        const s = this._local(ev);

        if (d.kind === "wp") {
          if (d.moved) {
            const p = d.route[d.index];
            // keep showing the dropped position until the generator's scenario update arrives
            this._pendingRoute = { entityId: d.entityId, route: d.route };
            this.opt.onMovePoint(d.entityId, d.index, p.lat, p.lon);
            this._showTip(0, 0, null);
          } else {
            this.opt.onSelect(d.entityId);
          }
          this.dirty = true;
          return;
        }
        if (d.moved) return; // was a pan

        // a click
        const im = this.toImage(s.x, s.y);
        if (this.mode === "calibrate") {
          if (this.opt.onCalibrateClick) this.opt.onCalibrateClick(im);
          return;
        }
        if (d.hit && d.hit.kind === "entity") return this.opt.onSelect(d.hit.entityId);
        if (d.hit && d.hit.kind === "wp") return this.opt.onSelect(d.hit.entityId);
        if (this.mode === "add" && this.opt.canEdit()) {
          const g = this.pixelToGeo(im.x, im.y);
          this.opt.onAddPoint(g.lat, g.lon);
        } else if (this.opt.onEmptyClick) {
          this.opt.onEmptyClick(this.pixelToGeo(im.x, im.y));
        }
      };
      c.addEventListener("pointerup", end);
      c.addEventListener("pointercancel", () => (this.drag = null));
      c.addEventListener("pointerleave", () => {
        if (!this.drag) this._showTip(0, 0, null);
      });
    }
  }

  window.SimSparkMap = { MapView, GeoFrame };
})();
