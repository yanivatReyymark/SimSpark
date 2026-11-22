'use strict';
// Body boxes on the ground plane: corners at a pose and the gap between two boxes (m).

// corners of a body box (forward, right) at a pose, in E/N
function corners(p, body) {
  const h = (p.heading * Math.PI) / 180;
  const fwd = [Math.sin(h), Math.cos(h)], right = [Math.cos(h), -Math.sin(h)];
  const out = [];
  for (const x of [body.min[0], body.max[0]]) for (const y of [body.min[1], body.max[1]])
    out.push([p.e + fwd[0] * x + right[0] * y, p.n + fwd[1] * x + right[1] * y]);
  return [out[0], out[1], out[3], out[2]]; // in order around the box
}

// gap between two convex polygons (0 if they overlap): separating axis + edge distances
function gap(a, b) {
  const axes = [];
  for (const poly of [a, b]) for (let i = 0; i < 4; i++) {
    const p = poly[i], q = poly[(i + 1) % 4];
    const len = Math.hypot(q[0] - p[0], q[1] - p[1]);
    axes.push([-(q[1] - p[1]) / len, (q[0] - p[0]) / len]);
  }
  let separated = false;
  for (const ax of axes) {
    const pa = a.map((v) => v[0] * ax[0] + v[1] * ax[1]), pb = b.map((v) => v[0] * ax[0] + v[1] * ax[1]);
    if (Math.max(...pa) < Math.min(...pb) || Math.max(...pb) < Math.min(...pa)) { separated = true; break; }
  }
  if (!separated) return 0;
  const segDist = (pt, p, q) => {
    const dx = q[0] - p[0], dy = q[1] - p[1];
    const t = Math.max(0, Math.min(1, ((pt[0] - p[0]) * dx + (pt[1] - p[1]) * dy) / (dx * dx + dy * dy)));
    return Math.hypot(pt[0] - p[0] - t * dx, pt[1] - p[1] - t * dy);
  };
  let best = Infinity;
  for (const [P, Q] of [[a, b], [b, a]]) for (const pt of P) for (let i = 0; i < 4; i++) best = Math.min(best, segDist(pt, Q[i], Q[(i + 1) % 4]));
  return best;
}

module.exports = { corners, gap };
