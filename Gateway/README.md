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
4. Create the first user (it asks for the password):
   `node server.js adduser <name> admin`
5. Start it: `start-gateway.cmd` (or `node server.js`), then open `https://<server>:8443`.

Allow TCP 8443 in Windows Firewall on the server. Allow TCP 7780 on the generator PC only from
the server.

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

## Files

| path | what |
|---|---|
| `config.json` | local settings (not in git) |
| `certs/` | `server.pfx` used by the gateway, `server.cer` to install on client PCs (not in git) |
| `data/users.json` | users with scrypt password hashes (not in git) |
| `data/secret.key` | session signing key, created on first run (not in git) |
| `data/audit.log` | one JSON line per login and command, with user and address |

## Testing without Unreal

```
node tools/mock-generator.js          # fake generator on :7780
node tools/selftest.js                # automated end-to-end checks (HTTP and HTTPS)
```
