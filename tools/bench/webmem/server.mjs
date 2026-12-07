// server.mjs — the test server of tools/bench/webmem (docs/WEBAPPS.md "Out of sight: memory"): a heavy "chat" page and
// a WebSocket that pushes a message every PERIOD ms carrying its send time, and nothing else. Localhost only.
import http from 'node:http';
import crypto from 'node:crypto';
import fs from 'node:fs';
import path from 'node:path';

const PORT = +process.env.PORT || 8765;
const PERIOD = +process.env.PERIOD || 20000;
const dir = path.dirname(new URL(import.meta.url).pathname);
const page = fs.readFileSync(path.join(dir, 'chat.html'));

const socks = new Set();
function frame(text) {
  const p = Buffer.from(text);
  const h = p.length < 126 ? Buffer.from([0x81, p.length]) : Buffer.from([0x81, 126, p.length >> 8, p.length & 255]);
  return Buffer.concat([h, p]);
}
const srv = http.createServer((req, res) => {
  if (req.url === '/' || req.url.startsWith('/?')) { res.writeHead(200, { 'content-type': 'text/html' }); res.end(page); return; }
  res.writeHead(404); res.end();
});
srv.on('upgrade', (req, sock) => {
  const key = req.headers['sec-websocket-key'];
  const acc = crypto.createHash('sha1').update(key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').digest('base64');
  sock.write(`HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: ${acc}\r\n\r\n`);
  socks.add(sock);
  sock.on('data', () => {});           // client frames (pongs) ignored
  sock.on('close', () => socks.delete(sock));
  sock.on('error', () => socks.delete(sock));
});
let n = 0;
setInterval(() => {
  n++;
  const msg = JSON.stringify({ n, t: Date.now() });
  for (const s of socks) s.write(frame(msg));
}, PERIOD);
srv.listen(PORT, '127.0.0.1', () => console.log(`listening ${PORT}`));
