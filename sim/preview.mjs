import { spawn } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { createServer } from 'node:http';
import { fileURLToPath } from 'node:url';

const binary = fileURLToPath(new URL('../build/Sentinel.app/Contents/MacOS/Sentinel', import.meta.url));
const page = readFileSync(new URL('preview.html', import.meta.url));
const simulator = spawn(binary, ['--stream'], { stdio: ['pipe', 'pipe', 'inherit'] });
const frame = Buffer.alloc(536 * 240 * 2);
let pending;
let received = 0;

simulator.stdout.on('data', chunk => {
  received += chunk.copy(frame, received);
  if (received === frame.length) {
    pending.end(Buffer.from(frame));
    pending = undefined;
    received = 0;
  }
});
simulator.on('exit', () => {
  pending?.destroy();
  server.close();
});

const server = createServer((req, res) => {
  const host = '127.0.0.1:' + server.address().port;
  res.setHeader('Cache-Control', 'no-store');
  res.setHeader('Content-Security-Policy', "default-src 'self'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; frame-ancestors 'none'");
  if (req.headers.host !== host) return res.writeHead(403).end();
  if (req.method === 'GET' && req.url === '/') {
    return res.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' }).end(page);
  }
  const match = /^\/frame\/(-?\d{1,3})\/(-?\d{1,3})$/.exec(req.url);
  if (!match || req.method !== 'POST' || req.headers.origin !== 'http://' + host) {
    return res.writeHead(403).end();
  }
  if (pending) return res.writeHead(429).end();
  pending = res;
  res.setHeader('Content-Type', 'application/octet-stream');
  simulator.stdin.write(match[1] + ' ' + match[2] + '\n');
});
server.listen(Number(process.env.PORT || 8736), '127.0.0.1', () => {
  console.log('Sentinel simulator: http://127.0.0.1:' + server.address().port);
});
