'use strict';
// Unreal 3D view (step 3.7): pass-through to Unreal's Pixel Streaming 2 signalling server.
//
// Unreal (editor or packaged) runs a small signalling + web server, by default on
// http://127.0.0.1:80, that serves the player page and its WebSocket on the same port.
// The browser only talks to the gateway: the page is served under /ps/ and its WebSocket,
// which the player opens on the page's own host with path "/", is piped through to Unreal.
// The video itself then flows peer to peer (WebRTC), not through the gateway.

const fs = require('fs');
const http = require('http');
const net = require('net');
const path = require('path');

// A copy of the player page ships with the gateway (public/vendor/pixelstreaming), so nothing
// has to be downloaded on a closed network. Files not found there are fetched from Unreal.
const LOCAL_DIR = path.join(__dirname, '..', 'public', 'vendor', 'pixelstreaming');
const LOCAL_TYPES = { '.html': 'text/html; charset=utf-8', '.js': 'application/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8', '.png': 'image/png', '.ico': 'image/x-icon' };

const PAGE_CSP = [
  "default-src 'self'",
  "script-src 'self'",
  "style-src 'self' 'unsafe-inline'",
  "img-src 'self' data: blob:",
  "media-src 'self' blob:",
  "font-src 'self'",
  "connect-src 'self' ws: wss:",
].join('; ');

class PixelStream {
  constructor(config) {
    const u = new URL((config && config.url) || 'http://127.0.0.1:80');
    this.host = u.hostname;
    this.port = Number(u.port) || 80;
    this.page = (config && config.page) || 'uiless.html';
  }

  /** Is the signalling server answering? Resolves { available, url }. */
  probe() {
    return new Promise((resolve) => {
      const sock = net.connect({ host: this.host, port: this.port });
      const done = (ok) => {
        sock.destroy();
        resolve({ available: ok, page: '/ps/' + this.page });
      };
      sock.setTimeout(800, () => done(false));
      sock.once('connect', () => done(true));
      sock.once('error', () => done(false));
    });
  }

  /** GET /ps/<file>: the local copy, else http://host:port/<file>. */
  proxyHttp(req, res, subPath) {
    if (req.method !== 'GET' && req.method !== 'HEAD') {
      res.writeHead(405, { 'Content-Type': 'text/plain' });
      return res.end('method not allowed');
    }
    const name = decodeURIComponent((subPath || '/').split('?')[0]).replace(/^\/+/, '');
    const local = path.normalize(path.join(LOCAL_DIR, name));
    if (name && local.startsWith(LOCAL_DIR + path.sep) && LOCAL_TYPES[path.extname(local)] && fs.existsSync(local) && fs.statSync(local).isFile()) {
      let body = fs.readFileSync(local);
      if (local.endsWith('.html')) body = Buffer.from(body.toString('utf8').replace(/<link[^>]+fonts\.(googleapis|gstatic)\.com[^>]*>/g, ''));
      res.writeHead(200, { 'Content-Type': LOCAL_TYPES[path.extname(local)], 'Cache-Control': 'no-cache', 'X-Content-Type-Options': 'nosniff', 'X-Frame-Options': 'SAMEORIGIN', 'Referrer-Policy': 'no-referrer', 'Content-Security-Policy': PAGE_CSP });
      return res.end(req.method === 'HEAD' ? undefined : body);
    }
    const up = http.request(
      { host: this.host, port: this.port, path: subPath || '/', method: req.method, headers: { host: `${this.host}:${this.port}` } },
      (upRes) => {
        const type = String(upRes.headers['content-type'] || '');
        const headers = {
          'Content-Type': type || 'application/octet-stream',
          'Cache-Control': 'no-cache',
          'X-Content-Type-Options': 'nosniff',
          'X-Frame-Options': 'SAMEORIGIN',
          'Referrer-Policy': 'no-referrer',
          'Content-Security-Policy': PAGE_CSP,
        };
        if (!type.startsWith('text/html')) {
          res.writeHead(upRes.statusCode, headers);
          return upRes.pipe(res);
        }
        // the player page links web fonts from the internet; a closed network has none
        const chunks = [];
        upRes.on('data', (c) => chunks.push(c));
        upRes.on('end', () => {
          const html = Buffer.concat(chunks).toString('utf8').replace(/<link[^>]+fonts\.(googleapis|gstatic)\.com[^>]*>/g, '');
          res.writeHead(upRes.statusCode, headers);
          res.end(html);
        });
      }
    );
    up.setTimeout(5000, () => up.destroy(new Error('timeout')));
    up.on('error', () => {
      if (res.headersSent) return res.destroy();
      res.writeHead(502, { 'Content-Type': 'text/plain; charset=utf-8' });
      res.end('Unreal stream is not running (Pixel Streaming)');
    });
    up.end();
  }

  /** The player's WebSocket: pipe the raw connection to Unreal's signalling server. */
  proxyUpgrade(req, socket, head) {
    const up = net.connect({ host: this.host, port: this.port });
    up.once('connect', () => {
      // Unreal's server only accepts its own origin (CORS filter), so speak as a local page.
      const lines = [`GET / HTTP/1.1`];
      for (let i = 0; i < req.rawHeaders.length; i += 2) {
        const name = req.rawHeaders[i];
        const lower = name.toLowerCase();
        if (lower === 'host' || lower === 'origin' || lower === 'cookie') continue;
        lines.push(`${name}: ${req.rawHeaders[i + 1]}`);
      }
      lines.push(`Host: ${this.host}:${this.port}`);
      lines.push(`Origin: http://${this.host === 'localhost' ? '127.0.0.1' : this.host}`);
      up.write(lines.join('\r\n') + '\r\n\r\n');
      if (head && head.length) up.write(head);
      up.pipe(socket);
      socket.pipe(up);
    });
    const close = () => {
      up.destroy();
      socket.destroy();
    };
    up.on('error', () => {
      if (!socket.destroyed) socket.write('HTTP/1.1 502 Bad Gateway\r\nConnection: close\r\nContent-Length: 0\r\n\r\n');
      close();
    });
    socket.on('error', close);
    up.on('close', () => socket.destroy());
    socket.on('close', () => up.destroy());
  }
}

module.exports = { PixelStream };
