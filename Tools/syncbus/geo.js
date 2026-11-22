'use strict';
// Local tangent plane around the scenario origin (same as Unreal and the web map).
const A = 6378137, F = 1 / 298.257223563, E2 = F * (2 - F), DEG = Math.PI / 180;
const GIVAT_NILI = { lat: 32.554545389568197, lon: 35.032441315466002 };
function frame(origin = GIVAT_NILI) {
  const s = Math.sin(origin.lat * DEG), w = 1 - E2 * s * s;
  const m = (A * (1 - E2)) / Math.pow(w, 1.5), n = A / Math.sqrt(w), c = Math.cos(origin.lat * DEG);
  return {
    toEN: (lat, lon) => ({ e: (lon - origin.lon) * DEG * n * c, n: (lat - origin.lat) * DEG * m }),
    toLatLon: (e, nn) => ({ lat: origin.lat + nn / m / DEG, lon: origin.lon + e / (n * c) / DEG }),
  };
}
module.exports = { frame, GIVAT_NILI };
