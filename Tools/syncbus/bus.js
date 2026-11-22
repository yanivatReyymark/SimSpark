'use strict';
// Joins the sync bus (UDP multicast) - shared by the monitor and the test participant.
const dgram = require('dgram');
const { decode, encode, DEFAULT_GROUP, DEFAULT_PORT } = require('./codec');

function joinBus({ group = DEFAULT_GROUP, port = DEFAULT_PORT, iface, onMessage, onError }) {
  const sock = dgram.createSocket({ type: 'udp4', reuseAddr: true });
  sock.on('error', (err) => (onError ? onError(err) : console.error('bus error:', err.message)));
  sock.on('message', (buf, rinfo) => {
    let msg = null;
    try { msg = decode(buf); } catch (err) { return onError && onError(new Error(`bad message from ${rinfo.address}: ${err.message}`)); }
    if (msg && onMessage) onMessage(msg, rinfo, buf.length);
  });
  return new Promise((resolve) => {
    sock.bind(port, () => {
      try { sock.addMembership(group, iface); } catch (err) { onError && onError(err); }
      sock.setMulticastTTL(1);
      sock.setMulticastLoopback(true);
      if (iface) sock.setMulticastInterface(iface);
      resolve({
        send: (msg) => new Promise((ok) => sock.send(encode(msg), port, group, () => ok())),
        close: () => sock.close(),
      });
    });
  });
}

module.exports = { joinBus };
