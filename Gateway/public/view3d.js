// 3D view of the scenario page: terrain (heights exported from Unreal, orthophoto on top), boxes
// for the static models, live entities and routes. Free-flight camera with mouse + WASD.
//
// Frame: x = East, y = up (altitude - base), z = -North, metres. E/N are the same local tangent
// plane around the map origin as the 2D map and Unreal.
//
// Controls
//   click the view         capture the mouse (Esc releases)    right-drag: look without capturing
//   W A S D                move (along the view)               Space / E: up    C / Q: down
//   Shift                  x4 speed                            wheel: base speed
//   left click (captured)  select the entity under the crosshair
//   F                      fly to the selected entity           G: follow it (camera rides behind)
import * as THREE from "./vendor/three/three.module.min.js";

const DEG = Math.PI / 180;
const WGS_A = 6378137.0, WGS_F = 1 / 298.257223563, WGS_E2 = WGS_F * (2 - WGS_F);

class GeoFrame {
  constructor(origin) {
    this.lat0 = origin.lat; this.lon0 = origin.lon;
    const s = Math.sin(this.lat0 * DEG), w = 1 - WGS_E2 * s * s;
    this.m = (WGS_A * (1 - WGS_E2)) / Math.pow(w, 1.5);
    this.n = WGS_A / Math.sqrt(w);
    this.c = Math.cos(this.lat0 * DEG);
  }
  toEN(lat, lon) { return { e: (lon - this.lon0) * DEG * this.n * this.c, n: (lat - this.lat0) * DEG * this.m }; }
  toLatLon(e, n) { return { lat: this.lat0 + n / this.m / DEG, lon: this.lon0 + e / (this.n * this.c) / DEG }; }
}

const KIND_STYLE = {
  wall: { color: 0xd8d4c8, opacity: 0.85 },
  building: { color: 0xc9b89a, opacity: 0.8 },
  bridge: { color: 0x9a9a9a, opacity: 0.35 },
  road: null, // drawn by the orthophoto
  object: { color: 0xb0b0b0, opacity: 0.6 },
};

export class View3D {
  /** options: { onSelect(id), onCursor({lat,lon,alt}), onStatus(text) } */
  constructor(container, options = {}) {
    this.container = container;
    this.opt = options;
    this.visible = false;

    this.renderer = new THREE.WebGLRenderer({ antialias: true });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio || 1, 2));
    this.renderer.outputColorSpace = THREE.SRGBColorSpace;
    this.canvas = this.renderer.domElement;
    this.canvas.className = "view3d-canvas";
    this.canvas.tabIndex = 0;
    container.appendChild(this.canvas);

    this.hud = document.createElement("div");
    this.hud.className = "view3d-hud";
    container.appendChild(this.hud);
    this.cross = document.createElement("div");
    this.cross.className = "view3d-cross";
    this.cross.hidden = true;
    container.appendChild(this.cross);
    this.help = document.createElement("div");
    this.help.className = "view3d-help";
    this.notice = document.createElement("div");
    this.notice.className = "view3d-notice";
    this.notice.hidden = true;
    container.appendChild(this.notice);
    const tr = (k, f) => (window.I18N ? I18N.t(k, f) : f);
    const setHelp = () => (this.help.innerHTML = tr("v3d.help", "Click: capture mouse (Esc frees) · Right-drag: look · <b>WASD</b> move · <b>Space/E</b> up · <b>C/Q</b> down · <b>Shift</b> fast · wheel: speed · <b>F</b> fly to selected · <b>G</b> follow · drag a point to move it, right-click it for the menu"));
    setHelp();
    window.addEventListener("simspark:lang", setHelp);
    container.appendChild(this.help);

    this.scene = new THREE.Scene();
    this.sky = new THREE.Color(0xbcd3e6);
    this.scene.background = this.sky;
    this.scene.fog = new THREE.Fog(this.sky, 400, 2500);
    this.camera = new THREE.PerspectiveCamera(65, 1, 0.3, 6000);
    this.camera.rotation.order = "YXZ";
    this.scene.add(new THREE.HemisphereLight(0xffffff, 0x8a7f6a, 1.6));
    const sun = new THREE.DirectionalLight(0xffffff, 1.2);
    sun.position.set(-0.5, 1, 0.3);
    this.scene.add(sun);

    this.groups = { terrain: new THREE.Group(), objects: new THREE.Group(), routes: new THREE.Group(), entities: new THREE.Group() };
    for (const g of Object.values(this.groups)) this.scene.add(g);

    this.map = null; this.frame = null; this.terrain = null; this.baseAlt = 0;
    this.entities = []; this.scenario = null; this.selected = null;
    this.entityMeshes = new Map(); // id -> { group, label, key }
    this.yaw = 0; this.pitch = -0.35;
    this.speed = 15; // m/s
    this.keys = new Set();
    this.follow = false;
    this.mode = "pan"; // pan | add
    this.drag = null;  // { entityId, index, route }
    this.routesDirty = true;
    this.lastTime = performance.now();
    this.cursorAt = 0;

    this._bindInput();
    new ResizeObserver(() => this._resize()).observe(container);
    this._resize();
    const loop = () => { requestAnimationFrame(loop); if (this.visible) this._frame(); };
    requestAnimationFrame(loop);
  }

  // ---------------------------------------------------------------- data

  async setMap(map) {
    if (!map) return;
    const same = this.map && this.map.id === map.id;
    this.map = map;
    this.frame = new GeoFrame(map.origin);
    const a = map.affine; // pixel -> E/N
    const det = a[0] * a[4] - a[1] * a[3];
    this.inv = [a[4] / det, -a[1] / det, -a[3] / det, a[0] / det]; // E/N (minus offset) -> pixel
    if (same && this.terrain) { this._applyTexture(); return; }
    this._clear(this.groups.terrain); this._clear(this.groups.objects);
    this.terrain = null;
    this._status("loading 3D terrain...");
    try {
      const info = await (await fetch(`/maps/${map.id}/terrain.json`, { cache: "no-cache" })).json();
      const buf = await (await fetch(`/maps/${map.id}/terrain.bin`, { cache: "no-cache" })).arrayBuffer();
      const heights = new Float32Array(buf);
      if (heights.length !== info.cols * info.rows) throw new Error("terrain.bin size does not match terrain.json");
      this.terrain = { ...info, heights };
      this.baseAlt = Math.floor(info.minAlt);
      this._buildTerrain();
      this._status("");
      if (!this._placed) this.lookAtEN(info.west + (info.cols - 1) * info.spacingM / 2, info.north - (info.rows - 1) * info.spacingM / 2, 350);
    } catch (err) {
      this._status("No 3D terrain for this map yet. In Unreal: Play, then \"Export 3D\" in the panel's Web row. Then press 2D and 3D again here (or reload the page).");
      this._noTerrain = true;
      console.log("[3d]", err);
      return;
    }
    try {
      const objs = await (await fetch(`/maps/${map.id}/objects.json`, { cache: "no-cache" })).json();
      let models = null;
      if (objs.vertexCount > 0) {
        try {
          const buf = await (await fetch(`/maps/${map.id}/models.bin`, { cache: "no-cache" })).arrayBuffer();
          if (buf.byteLength === objs.vertexCount * 12 + objs.indexCount * 4)
            models = { verts: new Float32Array(buf, 0, objs.vertexCount * 3), indices: new Uint32Array(buf, objs.vertexCount * 12, objs.indexCount) };
        } catch (err) { console.log("[3d] no models.bin", err); }
      }
      this._buildObjects(objs.objects || [], models);
    } catch (err) { console.log("[3d] no objects.json", err); }
    this.routesDirty = true;
  }

  setState(list) {
    this.entities = list || [];
    if (this.visible) this._syncEntities();
  }

  setScenario(doc) { this.scenario = doc; this.routesDirty = true; }

  setSelected(id) { this.selected = id; this.routesDirty = true; for (const m of this.entityMeshes.values()) m.key = ""; }

  setMode(mode) {
    this.mode = mode === "add" ? "add" : "pan";
    this.canvas.style.cursor = this.mode === "add" ? "copy" : "crosshair";
  }

  /** The whole map, seen from the south-west. */
  fit() {
    const t = this.terrain;
    if (!t) return;
    const w = (t.cols - 1) * t.spacingM, h = (t.rows - 1) * t.spacingM;
    this.lookAtEN(t.west + w / 2, t.north - h / 2, Math.max(w, h) * 0.95);
  }

  /** applyAffine: the 2D page previews a calibration -> re-drape the texture. */
  applyAffine(affine) { if (this.map) { this.map = { ...this.map, affine }; this.setMap(this.map); } }

  show(on) {
    this.visible = on;
    if (on && this._noTerrain && this.map) { this._noTerrain = false; this.setMap(this.map); } // exported meanwhile?
    this.container.hidden = !on;
    if (on) { this._resize(); this._syncEntities(); this.canvas.focus(); }
    else if (document.pointerLockElement === this.canvas) document.exitPointerLock();
  }

  /** Camera looks at a point from `dist` metres away, from the south-east, 35 deg down. */
  lookAtEN(e, n, dist = 120) {
    const h = this.heightAt(e, n);
    this.yaw = -35 * DEG; this.pitch = -35 * DEG;
    const dir = this._forward();
    this.camera.position.set(e - dir.x * dist, h - this.baseAlt - dir.y * dist, -n - dir.z * dist);
    this._placed = true;
    this.follow = false;
  }

  focusOn(lat, lon, dist = 80) { if (!this.frame) return; const p = this.frame.toEN(lat, lon); this.lookAtEN(p.e, p.n, dist); }

  /** The ground point the camera looks at (for switching back to 2D). */
  target() {
    if (!this.frame) return null;
    const hit = this._raycastGround(new THREE.Vector2(0, 0));
    const p = hit || this.camera.position.clone().add(this._forward().multiplyScalar(100));
    const g = this.frame.toLatLon(p.x, -p.z);
    const dist = hit ? this.camera.position.distanceTo(hit) : 100;
    return { lat: g.lat, lon: g.lon, dist };
  }

  heightAt(e, n) {
    const t = this.terrain;
    if (!t) return this.baseAlt;
    const fx = (e - t.west) / t.spacingM, fy = (t.north - n) / t.spacingM;
    const x0 = Math.max(0, Math.min(t.cols - 2, Math.floor(fx))), y0 = Math.max(0, Math.min(t.rows - 2, Math.floor(fy)));
    const tx = Math.max(0, Math.min(1, fx - x0)), ty = Math.max(0, Math.min(1, fy - y0));
    const H = t.heights, c = t.cols;
    const a = H[y0 * c + x0], b = H[y0 * c + x0 + 1], d = H[(y0 + 1) * c + x0], f = H[(y0 + 1) * c + x0 + 1];
    return (a * (1 - tx) + b * tx) * (1 - ty) + (d * (1 - tx) + f * tx) * ty;
  }

  // ---------------------------------------------------------------- building

  _buildTerrain() {
    const t = this.terrain;
    const step = Math.max(1, Math.ceil(Math.sqrt((t.cols * t.rows) / 400000))); // keep <= ~400k vertices
    const cols = Math.floor((t.cols - 1) / step) + 1, rows = Math.floor((t.rows - 1) / step) + 1;
    const pos = new Float32Array(cols * rows * 3);
    this._terrainEN = new Float32Array(cols * rows * 2);
    for (let r = 0; r < rows; r++) {
      for (let c = 0; c < cols; c++) {
        const i = r * cols + c, src = r * step * t.cols + c * step;
        const e = t.west + c * step * t.spacingM, n = t.north - r * step * t.spacingM;
        pos[i * 3] = e; pos[i * 3 + 1] = t.heights[src] - this.baseAlt; pos[i * 3 + 2] = -n;
        this._terrainEN[i * 2] = e; this._terrainEN[i * 2 + 1] = n;
      }
    }
    const idx = new Uint32Array((cols - 1) * (rows - 1) * 6);
    let k = 0;
    for (let r = 0; r < rows - 1; r++) for (let c = 0; c < cols - 1; c++) {
      const i = r * cols + c;
      idx[k++] = i; idx[k++] = i + cols; idx[k++] = i + 1;
      idx[k++] = i + 1; idx[k++] = i + cols; idx[k++] = i + cols + 1;
    }
    const geo = new THREE.BufferGeometry();
    geo.setAttribute("position", new THREE.BufferAttribute(pos, 3));
    geo.setAttribute("uv", new THREE.BufferAttribute(new Float32Array(cols * rows * 2), 2));
    geo.setIndex(new THREE.BufferAttribute(idx, 1));
    geo.computeVertexNormals();
    geo.computeBoundingSphere();
    this.terrainMesh = new THREE.Mesh(geo, new THREE.MeshBasicMaterial({ color: 0xb8ad94 }));
    this.groups.terrain.add(this.terrainMesh);

    // ground around the terrain, so the edge does not float in the sky
    const skirt = new THREE.Mesh(new THREE.PlaneGeometry(20000, 20000), new THREE.MeshBasicMaterial({ color: 0xa79f8a }));
    skirt.rotation.x = -Math.PI / 2;
    skirt.position.set(0, t.minAlt - this.baseAlt - 0.5, 0);
    this.groups.terrain.add(skirt);
    this._applyTexture();
  }

  /** Orthophoto from the tile pyramid onto the terrain (UV from the current affine). */
  _applyTexture() {
    const m = this.map, mesh = this.terrainMesh;
    if (!m || !mesh) return;
    const uv = mesh.geometry.attributes.uv, en = this._terrainEN, a = m.affine, inv = this.inv;
    for (let i = 0; i < uv.count; i++) {
      const de = en[i * 2] - a[2], dn = en[i * 2 + 1] - a[5];
      const px = inv[0] * de + inv[1] * dn, py = inv[2] * de + inv[3] * dn;
      uv.setXY(i, px / m.width, 1 - py / m.height);
    }
    uv.needsUpdate = true;

    const maxTex = this.renderer.capabilities.maxTextureSize || 4096;
    let z = m.maxZoom;
    while (z > 0 && Math.max(m.width, m.height) / Math.pow(2, m.maxZoom - z) > Math.min(maxTex, 4096)) z--;
    const factor = Math.pow(2, m.maxZoom - z);
    const w = Math.ceil(m.width / factor), h = Math.ceil(m.height / factor);
    const canvas = document.createElement("canvas");
    canvas.width = w; canvas.height = h;
    const ctx = canvas.getContext("2d");
    ctx.fillStyle = "#a79f8a"; ctx.fillRect(0, 0, w, h);
    const tex = new THREE.CanvasTexture(canvas);
    tex.colorSpace = THREE.SRGBColorSpace;
    tex.anisotropy = Math.min(8, this.renderer.capabilities.getMaxAnisotropy());
    tex.generateMipmaps = true;
    tex.minFilter = THREE.LinearMipmapLinearFilter;
    mesh.material.dispose();
    mesh.material = new THREE.MeshBasicMaterial({ map: tex });
    const nx = Math.ceil(w / m.tileSize), ny = Math.ceil(h / m.tileSize);
    let pending = nx * ny, redrawAt = 0;
    for (let y = 0; y < ny; y++) for (let x = 0; x < nx; x++) {
      const img = new Image();
      img.onload = () => {
        ctx.drawImage(img, x * m.tileSize, y * m.tileSize);
        const now = performance.now();
        if (--pending === 0 || now - redrawAt > 300) { tex.needsUpdate = true; redrawAt = now; }
      };
      img.onerror = () => { if (--pending === 0) tex.needsUpdate = true; };
      img.src = `/maps/${m.id}/${z}/${x}_${y}.jpg`;
    }
  }

  /** Static models: their real triangles (models.bin) merged by kind, or a box when there are none. */
  _buildObjects(list, models) {
    const byKind = {}; // kind -> { pos: [], idx: [] }
    const boxMats = {};
    for (const o of list) {
      const kind = KIND_STYLE[o.kind] === undefined ? "object" : o.kind;
      if (models && o.geo) {
        const [v0, vc, i0, ic] = o.geo;
        const k = byKind[kind] || (byKind[kind] = { pos: [], idx: [], count: 0 });
        const base = k.count;
        for (let v = v0; v < v0 + vc; v++) {
          const e = models.verts[v * 3], n = models.verts[v * 3 + 1], alt = models.verts[v * 3 + 2];
          k.pos.push(e, alt - this.baseAlt, -n);
        }
        for (let i = i0; i < i0 + ic; i++) k.idx.push(models.indices[i] - v0 + base);
        k.count += vc;
        continue;
      }
      const style = KIND_STYLE[kind] || KIND_STYLE.object;
      const mat = boxMats[kind] || (boxMats[kind] = new THREE.MeshLambertMaterial({ color: style.color, transparent: true, opacity: Math.min(style.opacity, 0.5), depthWrite: false }));
      const box = new THREE.Mesh(new THREE.BoxGeometry(o.l, o.h, o.w), mat);
      box.position.set(o.e, o.alt - this.baseAlt + o.h / 2, -o.n);
      box.rotation.y = -(o.heading - 90) * DEG;
      this.groups.objects.add(box);
    }
    const colors = { wall: 0xc9c3b5, building: 0xd2c2a2, bridge: 0xa7a7a2, road: 0x5d5f63, object: 0xb9b6ae };
    for (const [kind, k] of Object.entries(byKind)) {
      const geo = new THREE.BufferGeometry();
      geo.setAttribute("position", new THREE.Float32BufferAttribute(k.pos, 3));
      geo.setIndex(k.count > 65535 ? new THREE.Uint32BufferAttribute(k.idx, 1) : new THREE.Uint16BufferAttribute(k.idx, 1));
      geo.computeVertexNormals();
      const mesh = new THREE.Mesh(geo, new THREE.MeshLambertMaterial({ color: colors[kind] || colors.object, side: THREE.DoubleSide, polygonOffset: kind === "road", polygonOffsetFactor: -2, polygonOffsetUnits: -2 }));
      mesh.userData = { kind };
      this.groups.objects.add(mesh);
    }
  }

  _carGroup(color) {
    const g = new THREE.Group();
    const body = new THREE.Mesh(new THREE.BoxGeometry(4.6, 0.9, 1.9), new THREE.MeshLambertMaterial({ color }));
    body.position.y = 0.75;
    const cabin = new THREE.Mesh(new THREE.BoxGeometry(2.2, 0.6, 1.6), new THREE.MeshLambertMaterial({ color: 0x222831 }));
    cabin.position.set(-0.3, 1.5, 0);
    const nose = new THREE.Mesh(new THREE.BoxGeometry(0.3, 0.3, 1.0), new THREE.MeshBasicMaterial({ color: 0xfff2a8 }));
    nose.position.set(2.35, 0.8, 0);
    g.add(body, cabin, nose);
    return g;
  }

  _label(text, color) {
    const c = document.createElement("canvas");
    const ctx = c.getContext("2d");
    ctx.font = "bold 28px Segoe UI, Arial";
    const w = Math.ceil(ctx.measureText(text).width) + 20;
    c.width = w; c.height = 40;
    ctx.font = "bold 28px Segoe UI, Arial";
    ctx.fillStyle = "rgba(0,0,0,0.55)"; ctx.fillRect(0, 0, w, 40);
    ctx.fillStyle = color; ctx.fillText(text, 10, 29);
    const tex = new THREE.CanvasTexture(c);
    tex.colorSpace = THREE.SRGBColorSpace;
    const s = new THREE.Sprite(new THREE.SpriteMaterial({ map: tex, sizeAttenuation: false, depthTest: false }));
    s.scale.set((w / 40) * 0.035, 0.035, 1);
    s.renderOrder = 10;
    return s;
  }

  _syncEntities() {
    if (!this.frame) return;
    const seen = new Set();
    for (const e of this.entities) {
      const id = e.foreign ? `${e.ownerId || "?"}/${e.entityId}` : e.entityId;
      seen.add(id);
      const sel = !e.foreign && e.entityId === this.selected;
      const color = e.foreign ? 0xb44cff : sel ? 0xffc21a : e.motion && e.motion.blocked ? 0xff5a5a : 0x3d8bff;
      const key = `${color}|${e.entityId}|${e.motion && e.motion.blocked ? 1 : 0}`;
      let m = this.entityMeshes.get(id);
      if (!m || m.key !== key) {
        if (m) this.groups.entities.remove(m.group);
        const group = this._carGroup(color);
        const label = this._label(e.foreign ? `${e.entityId} (${e.ownerId || "foreign"})` : e.entityId, sel ? "#ffd75a" : e.foreign ? "#dca8ff" : "#ffffff");
        label.position.y = 3.2;
        group.add(label);
        group.userData = { entityId: e.entityId, foreign: !!e.foreign };
        this.groups.entities.add(group);
        m = { group, key };
        this.entityMeshes.set(id, m);
      }
      const p = this.frame.toEN(e.lat, e.lon);
      const ground = this.heightAt(p.e, p.n);
      const alt = Math.abs((e.alt || ground) - ground) < 3 ? ground : e.alt; // on a bridge: its own altitude
      m.group.position.set(p.e, alt - this.baseAlt, -p.n);
      m.group.rotation.y = -((e.headingDeg || 0) - 90) * DEG;
      m.state = e;
    }
    for (const [id, m] of this.entityMeshes) if (!seen.has(id)) { this.groups.entities.remove(m.group); this.entityMeshes.delete(id); }
  }

  _buildRoutes() {
    this._clear(this.groups.routes);
    this.routesDirty = false;
    if (!this.scenario || !this.frame || !this.terrain) return;
    for (const ent of this.scenario.entities || []) {
      const route = this.drag && this.drag.entityId === ent.id ? this.drag.route : ent.route || [];
      if (!route.length) continue;
      const sel = ent.id === this.selected;
      const color = sel ? 0xffb020 : 0x7fa7d9;
      const pts = [];
      const en = route.map((r) => this.frame.toEN(r.lat, r.lon));
      const state = this.entities.find((s) => !s.foreign && s.entityId === ent.id);
      if (state && sel) en.unshift(this.frame.toEN(state.lat, state.lon));
      for (let i = 0; i < en.length; i++) {
        const a = en[i], b = en[i + 1];
        if (!b) { pts.push(this._v(a.e, a.n, 0.4)); break; }
        const len = Math.hypot(b.e - a.e, b.n - a.n), steps = Math.max(1, Math.ceil(len / 2));
        for (let s = 0; s < steps; s++) pts.push(this._v(a.e + ((b.e - a.e) * s) / steps, a.n + ((b.n - a.n) * s) / steps, 0.4));
      }
      const line = new THREE.Line(new THREE.BufferGeometry().setFromPoints(pts), new THREE.LineBasicMaterial({ color, depthTest: false, transparent: true, opacity: sel ? 1 : 0.7 }));
      line.renderOrder = 5;
      this.groups.routes.add(line);
      const ball = new THREE.SphereGeometry(sel ? 0.9 : 0.6, 12, 8);
      const mat = new THREE.MeshBasicMaterial({ color });
      en.slice(state && sel ? 1 : 0).forEach((p, index) => {
        const s = new THREE.Mesh(ball, mat);
        s.position.copy(this._v(p.e, p.n, 0.9));
        s.userData = { waypoint: true, entityId: ent.id, index, lat: route[index].lat, lon: route[index].lon };
        this.groups.routes.add(s);
        // its number in the route, above it
        const n = this._numberSprite(index + 1, sel);
        n.position.copy(this._v(p.e, p.n, sel ? 2.4 : 2.0));
        this.groups.routes.add(n);
      });
    }
  }

  _v(e, n, up) { return new THREE.Vector3(e, this.heightAt(e, n) - this.baseAlt + up, -n); }

  /** A waypoint number; the materials are kept and shared, as routes are rebuilt often. */
  _numberSprite(number, sel) {
    this._numberMats = this._numberMats || new Map();
    const key = `${number}|${sel ? 1 : 0}`;
    let entry = this._numberMats.get(key);
    if (!entry) {
      const label = this._label(String(number), sel ? "#ffd75a" : "#cfe0ff");
      entry = { material: label.material, scale: label.scale.clone() };
      this._numberMats.set(key, entry);
    }
    const s = new THREE.Sprite(entry.material);
    s.scale.copy(entry.scale).multiplyScalar(sel ? 0.9 : 0.75);
    s.renderOrder = 11;
    s.userData = { shared: true };
    return s;
  }

  _clear(group) {
    for (const c of [...group.children]) {
      group.remove(c);
      c.traverse((o) => { if (o.geometry && !o.isSprite) o.geometry.dispose(); });
    }
  }

  // ---------------------------------------------------------------- input and frame

  _bindInput() {
    const c = this.canvas;
    let dragLook = false;
    c.addEventListener("contextmenu", (ev) => ev.preventDefault(), true);
    const ndcOf = (ev) => {
      const r = c.getBoundingClientRect();
      return new THREE.Vector2(((ev.clientX - r.left) / r.width) * 2 - 1, -((ev.clientY - r.top) / r.height) * 2 + 1);
    };
    const canEdit = () => !this.opt.canEdit || this.opt.canEdit();
    c.addEventListener("mousedown", (ev) => {
      c.focus();
      const locked = document.pointerLockElement === c;
      const ndc = locked ? new THREE.Vector2(0, 0) : ndcOf(ev);
      if (ev.button === 2) {
        const wp = locked ? null : this._pickWaypoint(ndc);
        if (wp && canEdit() && this.opt.onWaypointMenu) { this._menuAt = wp; return; } // menu on contextmenu
        dragLook = true;
        return;
      }
      if (ev.button !== 0) return;
      if (this.mode === "add") {
        // add a waypoint where the cursor (or the crosshair) meets the ground
        const hit = this._raycastGround(ndc);
        if (hit && canEdit() && this.opt.onAddPoint) { const g = this.frame.toLatLon(hit.x, -hit.z); this.opt.onAddPoint(g.lat, g.lon); }
        return;
      }
      if (!locked) {
        const wp = this._pickWaypoint(ndc);
        if (wp && canEdit()) {
          const ent = (this.scenario.entities || []).find((x) => x.id === wp.entityId);
          this.drag = { entityId: wp.entityId, index: wp.index, route: (ent.route || []).map((p) => ({ ...p })), moved: false };
          if (this.opt.onSelect && wp.entityId !== this.selected) this.opt.onSelect(wp.entityId);
          return;
        }
      }
      if (this._pick(ndc)) return;
      if (!locked) c.requestPointerLock();
    });
    c.addEventListener("contextmenu", (ev) => {
      if (this._menuAt) { const wp = this._menuAt; this._menuAt = null; this.opt.onWaypointMenu(wp.entityId, wp.index, { lat: wp.lat, lon: wp.lon }); }
    });
    c.addEventListener("mousemove", (ev) => {
      if (document.pointerLockElement === c || !this.frame) return;
      const ndc = ndcOf(ev);
      if (this.drag) {
        const hit = this._raycastGround(ndc);
        if (hit) {
          const g = this.frame.toLatLon(hit.x, -hit.z);
          this.drag.route[this.drag.index] = { lat: g.lat, lon: g.lon };
          this.drag.moved = true;
          this.routesDirty = true;
        }
      }
      const now = performance.now();
      if (now - (this._hoverAt || 0) > 60) {
        this._hoverAt = now;
        const hit = this._raycastGround(ndc);
        if (hit && this.opt.onCursor) { const g = this.frame.toLatLon(hit.x, -hit.z); this.opt.onCursor({ lat: g.lat, lon: g.lon }); }
        this._mouseOverGround = !!hit;
        if (!this.drag && this.mode !== "add") c.style.cursor = this._pickWaypoint(ndc) ? "grab" : "crosshair";
      }
    });
    window.addEventListener("mouseup", (ev) => {
      if (ev.button !== 0 || !this.drag) return;
      const d = this.drag;
      this.drag = null;
      if (d.moved && this.opt.onMovePoint) {
        const p = d.route[d.index];
        this.scenario = { ...this.scenario, entities: this.scenario.entities.map((x) => (x.id === d.entityId ? { ...x, route: d.route } : x)) }; // optimistic
        this.opt.onMovePoint(d.entityId, d.index, p.lat, p.lon);
      }
      this.routesDirty = true;
    });
    window.addEventListener("mouseup", (ev) => { if (ev.button === 2) dragLook = false; });
    window.addEventListener("mousemove", (ev) => {
      if (!this.visible) return;
      if (document.pointerLockElement === c || dragLook) {
        this.yaw -= ev.movementX * 0.0022;
        this.pitch = Math.max(-1.55, Math.min(1.55, this.pitch - ev.movementY * 0.0022));
        this.follow = false;
      }
    });
    document.addEventListener("pointerlockchange", () => { this.cross.hidden = document.pointerLockElement !== c; });
    c.addEventListener("wheel", (ev) => {
      ev.preventDefault();
      this.speed = Math.max(1, Math.min(300, this.speed * (ev.deltaY < 0 ? 1.25 : 0.8)));
    }, { passive: false });
    const typing = () => { const t = document.activeElement; return t && (t.tagName === "INPUT" || t.tagName === "SELECT" || t.tagName === "TEXTAREA"); };
    window.addEventListener("keydown", (ev) => {
      if (!this.visible || typing()) return;
      const k = ev.code;
      if (["KeyW", "KeyA", "KeyS", "KeyD", "KeyQ", "KeyE", "KeyC", "Space", "ShiftLeft", "ShiftRight"].includes(k)) { this.keys.add(k); ev.preventDefault(); this.follow = false; }
      if (k === "KeyF") this._flyToSelected();
      if (k === "KeyG") this.follow = !this.follow;
    });
    window.addEventListener("keyup", (ev) => this.keys.delete(ev.code));
    window.addEventListener("blur", () => this.keys.clear());
  }

  _pick(ndc) {
    const ray = new THREE.Raycaster();
    ray.setFromCamera(ndc, this.camera);
    const hits = ray.intersectObjects(this.groups.entities.children, true);
    for (const h of hits) {
      let o = h.object;
      while (o && !o.userData.entityId) o = o.parent;
      if (o && !o.userData.foreign) { if (this.opt.onSelect) this.opt.onSelect(o.userData.entityId); return true; }
    }
    return false;
  }

  _pickWaypoint(ndc) {
    const ray = new THREE.Raycaster();
    ray.setFromCamera(ndc, this.camera);
    const balls = this.groups.routes.children.filter((o) => o.userData.waypoint);
    // spheres are small: also accept a near miss within ~12 px
    const hit = ray.intersectObjects(balls, false)[0];
    if (hit) return hit.object.userData;
    let best = null, bestD = 12;
    const r = this.canvas.getBoundingClientRect();
    for (const b of balls) {
      const p = b.position.clone().project(this.camera);
      if (p.z > 1) continue;
      const d = Math.hypot(((p.x - ndc.x) * r.width) / 2, ((p.y - ndc.y) * r.height) / 2);
      if (d < bestD) { bestD = d; best = b.userData; }
    }
    return best;
  }

  _flyToSelected() {
    const m = [...this.entityMeshes.values()].find((x) => x.group.userData.entityId === this.selected && !x.group.userData.foreign);
    if (!m) return;
    const p = m.group.position;
    const dir = this._forward();
    this.camera.position.set(p.x - dir.x * 25, p.y - dir.y * 25 + 2, p.z - dir.z * 25);
  }

  _forward() {
    return new THREE.Vector3(-Math.sin(this.yaw) * Math.cos(this.pitch), Math.sin(this.pitch), -Math.cos(this.yaw) * Math.cos(this.pitch));
  }

  _raycastGround(ndc) {
    if (!this.terrainMesh) return null;
    const ray = new THREE.Raycaster();
    ray.setFromCamera(ndc, this.camera);
    const hit = ray.intersectObject(this.terrainMesh, false)[0];
    return hit ? hit.point : null;
  }

  _frame() {
    const now = performance.now();
    const dt = Math.min(0.1, (now - this.lastTime) / 1000);
    this.lastTime = now;
    if (this.routesDirty) this._buildRoutes();

    // movement
    const k = this.keys, cam = this.camera;
    const fwd = this._forward();
    const right = new THREE.Vector3(Math.cos(this.yaw), 0, -Math.sin(this.yaw));
    const move = new THREE.Vector3();
    if (k.has("KeyW")) move.add(fwd);
    if (k.has("KeyS")) move.sub(fwd);
    if (k.has("KeyD")) move.add(right);
    if (k.has("KeyA")) move.sub(right);
    if (k.has("Space") || k.has("KeyE")) move.y += 1;
    if (k.has("KeyC") || k.has("KeyQ")) move.y -= 1;
    if (move.lengthSq() > 0) {
      const fast = k.has("ShiftLeft") || k.has("ShiftRight") ? 4 : 1;
      cam.position.addScaledVector(move.normalize(), this.speed * fast * dt);
    }
    if (this.follow) {
      const m = [...this.entityMeshes.values()].find((x) => x.group.userData.entityId === this.selected && !x.group.userData.foreign);
      if (m) {
        const p = m.group.position, h = m.group.rotation.y;
        const back = new THREE.Vector3(-Math.cos(h), 0, Math.sin(h));
        const want = new THREE.Vector3(p.x + back.x * 14, p.y + 6, p.z + back.z * 14);
        cam.position.lerp(want, 1 - Math.exp(-dt * 4));
        const d = new THREE.Vector3(p.x, p.y + 1.5, p.z).sub(cam.position);
        this.yaw = Math.atan2(-d.x, -d.z);
        this.pitch = Math.atan2(d.y, Math.hypot(d.x, d.z));
      }
    }
    // never under the ground
    if (this.frame) {
      const g = this.heightAt(cam.position.x, -cam.position.z) - this.baseAlt + 1.2;
      if (cam.position.y < g) cam.position.y = g;
    }
    cam.rotation.set(this.pitch, this.yaw, 0);

    this._syncEntities();
    // waypoints keep a usable size on screen when seen from far away
    for (const b of this.groups.routes.children) {
      if (b.userData.waypoint) b.scale.setScalar(Math.max(1, cam.position.distanceTo(b.position) / 70));
    }
    this.renderer.render(this.scene, cam);

    // HUD, a few times a second
    if (now - this.cursorAt > 150 && this.frame) {
      this.cursorAt = now;
      const g = this.frame.toLatLon(cam.position.x, -cam.position.z);
      const agl = cam.position.y + this.baseAlt - this.heightAt(cam.position.x, -cam.position.z);
      const heading = ((-this.yaw / DEG) % 360 + 360) % 360;
      this.hud.textContent = `3D  ·  camera ${g.lat.toFixed(6)}, ${g.lon.toFixed(6)}  ·  ${agl.toFixed(0)} m above ground  ·  heading ${heading.toFixed(0)}°  ·  speed ${this.speed.toFixed(0)} m/s${this.follow ? "  ·  following " + this.selected : ""}`;
      const hit = this._raycastGround(new THREE.Vector2(0, 0));
      if (hit && this.opt.onCursor) { const c = this.frame.toLatLon(hit.x, -hit.z); this.opt.onCursor({ lat: c.lat, lon: c.lon }); }
      if (this.opt.onCamera) {
        const ahead = hit || cam.position.clone().add(fwd.clone().setY(0).normalize().multiplyScalar(120));
        const tg = this.frame.toLatLon(ahead.x, -ahead.z);
        // footprint on the ground: the 4 screen corners; a corner above the horizon ends 2 km out
        const fwdFlat = fwd.clone().setY(0);
        if (fwdFlat.lengthSq() < 1e-6) fwdFlat.set(0, 0, -1);
        fwdFlat.normalize();
        const footprint = [[-1, -1], [1, -1], [1, 1], [-1, 1]].map(([x, y]) => {
          let p = this._raycastGround(new THREE.Vector2(x, y));
          if (!p || p.distanceTo(cam.position) > 2000) {
            const dir = new THREE.Vector3(x, y, 0.5).unproject(cam).sub(cam.position).setY(0);
            if (dir.lengthSq() < 1e-6) dir.copy(fwdFlat);
            p = cam.position.clone().add(dir.normalize().multiplyScalar(2000));
          }
          const q = this.frame.toLatLon(p.x, -p.z);
          return { lat: q.lat, lon: q.lon };
        });
        this.opt.onCamera({ cam: { lat: g.lat, lon: g.lon }, target: { lat: tg.lat, lon: tg.lon }, fovDeg: cam.fov * cam.aspect, footprint });
      }
    }
  }

  /** Client coordinates of a geographic point in this view, or null when behind the camera / off screen. */
  screenOf(lat, lon, alt) {
    if (!this.frame || !this.visible) return null;
    const p = this.frame.toEN(lat, lon);
    const ground = this.heightAt(p.e, p.n);
    const y = (alt != null && Math.abs(alt - ground) >= 3 ? alt : ground) - this.baseAlt + 1.5;
    const v = new THREE.Vector3(p.e, y, -p.n).project(this.camera);
    if (v.z > 1 || v.x < -1 || v.x > 1 || v.y < -1 || v.y > 1) return null;
    const r = this.canvas.getBoundingClientRect();
    return { x: r.left + ((v.x + 1) / 2) * r.width, y: r.top + ((1 - v.y) / 2) * r.height };
  }

  _resize() {
    const w = this.container.clientWidth || 1, h = this.container.clientHeight || 1;
    this.renderer.setSize(w, h, false);
    this.camera.aspect = w / h;
    this.camera.updateProjectionMatrix();
  }

  _status(text) {
    if (this.opt.onStatus) this.opt.onStatus(text);
    this.notice.textContent = text;
    this.notice.hidden = !text;
  }
}
