'use strict';
// Minimal WebSocket server side (RFC 6455) on top of Node's http 'upgrade' event.
// Text messages only; ping/pong handled; no extensions. No npm dependencies.

const crypto = require('crypto');
const { EventEmitter } = require('events');

const GUID = '258EAFA5-E914-47DA-95CA-C5AB0DC85B11';
const MAX_MESSAGE = 4 * 1024 * 1024;

class WsConnection extends EventEmitter {
  constructor(socket, req) {
    super();
    this.socket = socket;
    this.req = req;
    this.buffer = Buffer.alloc(0);
    this.fragments = [];
    this.fragmentIsText = false;
    this.open = true;
    this.lastSeen = Date.now();

    socket.setNoDelay(true);
    socket.on('data', (chunk) => this._onData(chunk));
    socket.on('close', () => this._closed());
    socket.on('error', () => this._closed());
  }

  send(text) {
    if (!this.open) return;
    this._writeFrame(0x1, Buffer.from(text, 'utf8'));
  }

  close(code = 1000) {
    if (!this.open) return;
    const payload = Buffer.alloc(2);
    payload.writeUInt16BE(code, 0);
    this._writeFrame(0x8, payload);
    this.open = false;
    this.socket.end();
  }

  ping() {
    if (this.open) this._writeFrame(0x9, Buffer.alloc(0));
  }

  _closed() {
    if (this.socket.destroyed === false) this.socket.destroy();
    if (this.emittedClose) return;
    this.emittedClose = true;
    this.open = false;
    this.emit('close');
  }

  _writeFrame(opcode, payload) {
    const length = payload.length;
    let header;
    if (length < 126) {
      header = Buffer.from([0x80 | opcode, length]);
    } else if (length <= 0xffff) {
      header = Buffer.alloc(4);
      header[0] = 0x80 | opcode;
      header[1] = 126;
      header.writeUInt16BE(length, 2);
    } else {
      header = Buffer.alloc(10);
      header[0] = 0x80 | opcode;
      header[1] = 127;
      header.writeBigUInt64BE(BigInt(length), 2);
    }
    try {
      this.socket.write(Buffer.concat([header, payload]));
    } catch (_) {
      this._closed();
    }
  }

  _onData(chunk) {
    this.lastSeen = Date.now();
    this.buffer = this.buffer.length ? Buffer.concat([this.buffer, chunk]) : chunk;

    while (this.buffer.length >= 2) {
      const b0 = this.buffer[0];
      const b1 = this.buffer[1];
      const fin = (b0 & 0x80) !== 0;
      const opcode = b0 & 0x0f;
      const masked = (b1 & 0x80) !== 0;
      let length = b1 & 0x7f;
      let offset = 2;

      if (length === 126) {
        if (this.buffer.length < 4) return;
        length = this.buffer.readUInt16BE(2);
        offset = 4;
      } else if (length === 127) {
        if (this.buffer.length < 10) return;
        const big = this.buffer.readBigUInt64BE(2);
        if (big > BigInt(MAX_MESSAGE)) return this.close(1009);
        length = Number(big);
        offset = 10;
      }
      if (length > MAX_MESSAGE) return this.close(1009);
      // clients must mask (RFC 6455 5.1)
      if (!masked) return this.close(1002);
      if (this.buffer.length < offset + 4 + length) return;

      const mask = this.buffer.subarray(offset, offset + 4);
      const payload = Buffer.from(this.buffer.subarray(offset + 4, offset + 4 + length));
      for (let i = 0; i < payload.length; i++) payload[i] ^= mask[i & 3];
      this.buffer = this.buffer.subarray(offset + 4 + length);

      switch (opcode) {
        case 0x1:
        case 0x2:
          this.fragments = [payload];
          this.fragmentIsText = opcode === 0x1;
          if (fin) this._deliver();
          break;
        case 0x0:
          this.fragments.push(payload);
          if (this.fragments.reduce((n, b) => n + b.length, 0) > MAX_MESSAGE) return this.close(1009);
          if (fin) this._deliver();
          break;
        case 0x8:
          this.close(payload.length >= 2 ? payload.readUInt16BE(0) : 1000);
          return;
        case 0x9:
          this._writeFrame(0xa, payload);
          break;
        default:
          break; // pong / reserved
      }
    }
  }

  _deliver() {
    const data = Buffer.concat(this.fragments);
    this.fragments = [];
    if (this.fragmentIsText) this.emit('message', data.toString('utf8'));
  }
}

/** Completes the handshake for an http 'upgrade' request. Returns a WsConnection, or null after rejecting. */
function acceptUpgrade(req, socket) {
  const key = req.headers['sec-websocket-key'];
  if (!key || (req.headers.upgrade || '').toLowerCase() !== 'websocket') {
    rejectUpgrade(socket, 400, 'Bad Request');
    return null;
  }
  const accept = crypto.createHash('sha1').update(key + GUID).digest('base64');
  socket.write(
    'HTTP/1.1 101 Switching Protocols\r\n' +
      'Upgrade: websocket\r\n' +
      'Connection: Upgrade\r\n' +
      `Sec-WebSocket-Accept: ${accept}\r\n\r\n`
  );
  return new WsConnection(socket, req);
}

function rejectUpgrade(socket, status, text) {
  try {
    socket.write(`HTTP/1.1 ${status} ${text}\r\nConnection: close\r\nContent-Length: 0\r\n\r\n`);
  } finally {
    socket.destroy();
  }
}

module.exports = { acceptUpgrade, rejectUpgrade, WsConnection };
