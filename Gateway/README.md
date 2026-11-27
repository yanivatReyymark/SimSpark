# SimSpark Web gateway

The single entry point for browsers (step 3.3 in the plan, protocol in `Docs/ScenarioAPI.md`).
Browsers log in over HTTPS and use one WebSocket, `/api`. The gateway keeps one connection to the
generator's Scenario API, caches the scenario state, fans it out, checks every command against the
user's role, and writes an audit log.

```
 browsers ──HTTPS / WSS──▶  gateway (server PC, :8443)  ──WS (LAN)──▶  generator (Unreal, :7780)
```

**Requirements:** Node.js 22 or later. No npm packages, so the folder can be copied as is to a
closed network.

## First run (Windows)

1. Install Node.js LTS (22+) on the server PC.
2. In this folder, copy `config.example.json` to `config.json` and set `generator.url` to the
   generator PC (for example `ws://10.0.0.20:7780/scenario`).
3. Create an HTTPS certificate:
   `powershell -ExecutionPolicy Bypass -File make-cert.ps1 -HostName <server-name> -IpAddress <server-ip>`
   Without a certificate the gateway still runs, over plain HTTP, and prints a warning.
   The certificate is self-signed, so browsers show "Not secure" (the traffic is still encrypted)
   until it is trusted: on every PC that opens the page run
   `powershell -ExecutionPolicy Bypass -File trust-cert.ps1` (with `-CertFile <copy of certs\server.cer>`
   on other PCs), answer Yes, and restart the browser. Use the server name you gave `-HostName`
   (or localhost on the server itself) in the address - other names do not match the certificate.
4. Create the first user (it asks for the password):
   `node server.js adduser <name> admin`
5. Start it: `start-gateway.cmd` (or `node server.js`), then open `https://<server>:8443`.

**From Unreal (same PC):** the scenario panel has a row *Web: Start / Open in browser / Stop*.
Start runs `node server.js` hidden in this folder (output in `data\gateway.log`); the status turns
green with the URL once the gateway is connected to the generator. Stop only stops a gateway
started from the panel. It keeps running after Play stops.

Allow TCP 8443 in Windows Firewall on the server. Allow TCP 7780 on the generator PC only from
the server.

**Run in the background** (starts at boot, restarts if it stops, opens the firewall port):
`powershell -ExecutionPolicy Bypass -File install-service.ps1` as Administrator
(`uninstall-service.ps1` removes it). Output goes to `data\gateway.log`;
`/api/health` answers without login for monitoring.

**Closed network:** `make-offline-package.ps1 -NodeInstaller <node-v22-x64.msi>` builds a folder to
carry over; the full procedure is in `Docs/ClosedNetwork.md` (Hebrew).

## Panels and layouts

Every window of the interface is a panel with four states: **collapsed** (only its header,
a handle - click it to peek), **peek** (a short summary), **docked** (full, attached to the left,
right or bottom edge) and **floating** (full, anywhere). Drag a docked panel by its title to pull
it loose; drag a floating one to an edge to dock it (a dashed frame shows where); resize from
the edges. The arrangement is saved per user on the gateway (`data/layouts/<user>.json`) and
restored on the next login; named layouts are managed under Settings > Layouts.

## 3D view

The **3D** button on the map (or the V key) switches between the 2D map and a 3D view of the same
place: the terrain with the orthophoto on it, boxes for the static models (walls, buildings,
bridges), the live entities and the routes. Each browser has its own camera.

Controls: click the view to capture the mouse (Esc frees it), or hold the right button to look;
**W A S D** move along the view, **Space/E** up, **C/Q** down, **Shift** x4, wheel changes the
speed; with the mouse captured, a left click selects the entity under the crosshair; **F** flies
to the selected entity, **G** follows it. **Add points** and **Fit** work in 3D too: in Add mode a
click on the ground adds a waypoint; drag a waypoint to move it, right-click it for the menu.

The terrain comes from Unreal: press Play, then **Export 3D** in the panel's Web row. It writes
`public/maps/<id>/terrain.bin`, `terrain.json`, `objects.json` and `models.bin`: heights from the
Landscape on a 1 m grid over the orthophoto, and the static models with collision as their real
triangles (lowest LOD; a translucent box only when the mesh data cannot be read). Export
again after moving models or changing the calibration. three.js (MIT) is in `public/vendor/three`,
so nothing is fetched from the internet.

## Stopping the gateway

**Stop** in the Unreal panel ends the gateway wherever it was started (console window, background
task, an earlier editor session): the gateway records its process id in `data/control.json` and
`node tools/stop.js` ends that process. Then **Start** runs the current code.

## Unreal 3D view (Pixel Streaming)

In 3D, the selector next to the **2D** button chooses where the picture comes from:
**WebGL** (drawn in the browser, the default) or **Unreal** (the picture Unreal renders,
streamed as video with Unreal's Pixel Streaming 2 plugin, which the project enables).

1. In Unreal press **Play**: about a second later the picture starts streaming by itself. In the
   editor the SimSpark module starts Pixel Streaming's level editor viewport stream, where Play runs
   (the same as Pixel Streaming > Stream Level Editor), and stops it when Play ends;
   `-SimSparkNoAutoStream` turns this off, and clicks and keys in the web reach
   SimSpark's own controls (select an entity, add and drag waypoints, WASD). Unreal runs its own
   signalling server on this PC (port 80 for viewers, 8888 for the streamer). Without Play,
   **Pixel Streaming > Stream Level Editor** streams the editor window instead.
2. In the web page: switch to 3D and choose **Unreal**. If the stream is not running yet the view
   says so; click the message to try again.

The gateway serves the player page itself (`public/vendor/pixelstreaming`, MIT, from Epic's
PixelStreamingInfrastructure) at `/ps/`, so nothing is downloaded on a closed network, and passes
the player's WebSocket through to Unreal. The video then flows directly between Unreal and the
browser (WebRTC), on the local network. Only a logged-in user gets the page or the WebSocket.
While the web shows the Unreal picture it sends `view.streamMode`, and Unreal hides its own panel
and on-screen messages (the web has its own panels); switching back to WebGL shows them again.
For now there is one shared stream: whoever moves the camera moves it for everyone watching.
If Unreal's viewer port is not 80, set it in `config.json`:
`"pixelStreaming": { "url": "http://127.0.0.1:<port>" }`.

## Roles

| role | may |
|---|---|
| `viewer` | watch, list scenario files, move the generator's camera |
| `uut-operator` | as viewer (stage 4: control of its own UUT entities) |
| `operator` | everything on the generator's entities: clock, motion, routes, save / load |
| `admin` | as operator, plus user management (Users panel in the page) |

Role changes and deleted users take effect on the user's next command.

## Users from the command line

```
node server.js adduser <name> <viewer|uut-operator|operator|admin>
node server.js deluser <name>
node server.js users
```

## Generator token

To stop anything except the gateway from controlling the generator, set the same secret in both:

* Unreal `Config/DefaultGame.ini`:
  ```ini
  [/Script/ScenarioCore.ScenarioApi]
  OperatorToken=<secret>
  ```
* gateway `config.json`: `"generator": { "token": "<secret>" }`

## Maps

The page shows a 2D map built from an orthophoto, cut into tiles under `public/maps/<id>/`
(`map.json` + `<z>/<x>_<y>.jpg`). To add or replace a map (Python 3 + Pillow, once, on any PC):

```
python tools/make-tiles.py <ortho.png> <id> "<name>" <georef.json>
```

`georef.json` maps full-resolution image pixels to metres east / north of the scenario's
georeference origin (`tools/givatnili.georef.json` is the Givat Nili one). Its first version
was fitted to the Unreal geometry (highway, tunnel portals, container compound); an admin can
refine it in the page (**Map calibration**): park an entity on a recognisable spot, press
**Pick**, click that spot on the photo; two or more spread-out points give a scale, rotation and
shift fit, saved to `data/maps/<id>.json`.

In the map: wheel = zoom, drag = pan, **Add points** = click to append waypoints to the
selected entity, drag a waypoint = move it, right-click a waypoint = edit / insert / delete,
hover = coordinates. Map imagery is only served to logged-in users.

To give the source orthophoto itself GIS georeferencing (Israel TM Grid, EPSG:2039; world
file + .prj + .aux.xml next to the PNG, opened in place by QGIS / ArcGIS / GDAL), run after any
calibration: `python tools/write-worldfiles.py [--geotiff] givatnili <ortho.png> [...]` (needs pyproj; `--geotiff` also writes a GeoTIFF and needs rasterio).

## Files

| path | what |
|---|---|
| `config.json` | local settings (not in git) |
| `certs/` | `server.pfx` used by the gateway, `server.cer` to install on client PCs (not in git) |
| `data/users.json` | users with scrypt password hashes (not in git) |
| `data/secret.key` | session signing key, created on first run (not in git) |
| `data/audit.log` | one JSON line per login and command, with user and address |
| `data/maps/<id>.json` | saved map calibration (not in git) |
| `public/maps/<id>/` | map tiles and `map.json` (in git) |

## Testing without Unreal

```
node tools/mock-generator.js          # fake generator on :7780
node tools/selftest.js                # automated end-to-end checks (HTTP and HTTPS)
```
