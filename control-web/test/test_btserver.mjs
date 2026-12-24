// Test gegen einen laufenden btserver (conf/lokdef.csv.sample-raspi, SRCP egal/fake): node test/test_btserver.mjs [ws://127.0.0.1:3031/]
// (Node >= 22: globales WebSocket)
import assert from 'node:assert/strict';
import net from 'node:net';
import { BtSocket } from '../btsocket.js';

const url = process.argv[2] || 'ws://127.0.0.1:3031/';
const bt = new BtSocket(url);
const helo = await bt.connect();
assert.equal(helo._type, 'HELO');
const locos = await bt.request('GETLOCOS');
assert.equal(locos._type, 'GETLOCOS_REPLY');
const addr = locos.info[0].addr;
assert.equal((await bt.request('PING'))._type, 'STATUS_REPLY');
const f = await bt.request('GETFUNCTIONS', { addr });
assert.ok(f.info.length > 0);
const img = await bt.request('GETIMAGE', { imgname: locos.info[0].imgname });
assert.equal(Buffer.from(img.img, 'base64').subarray(1, 4).toString(), 'PNG');
let s = await bt.request('ACC', { addr });
const v0 = Math.abs(s.info[0].speed);
s = await bt.request('ACC', { addr });
assert.ok(Math.abs(s.info[0].speed) > v0);
s = await bt.request('STOP', { addr });
assert.equal(Math.abs(s.info[0].speed), 1);
const newDir = -s.info[0].speed; // Richtung umdrehen (gleiche Richtung -> server antwortet mit leerer info)
s = await bt.request('DIR', { addr, dir: newDir });
assert.equal(s.info[0].speed, newDir);

// ungültige nachricht -> close 1007 mit begründung, server läuft weiter
for (const bad of ['{"_type":"NOPE"}', '{"_type":"ACC"}', '{"_type":"ACC","addr":"x"}', 'kein json', '{"_type":"ACC","addr":3,"x":1}']) {
  const b = new BtSocket(url); await b.connect();
  const closed = new Promise((r) => (b.onclose = r));
  b.ws.send(bad);
  const e = await closed;
  assert.equal(e.code, 1007, bad);
  assert.ok(e.reason.length > 0);
}
// binary frame -> 1007
{ const b = new BtSocket(url); await b.connect(); const c = new Promise((r) => (b.onclose = r)); b.ws.send(new Uint8Array([1, 2, 3])); assert.equal((await c).code, 1007); }
// fremder Origin -> 403 (nur mit Node/undici testbar: dort kann Origin nicht gesetzt werden -> übersprungen)
bt.close();

// altes binäres Protokoll auf Port 3030 muss weiter gehen: server schickt HELO (4 byte länge LE, dann msg id 5, 1 byte)
const port = Number(new URL(url).port) - 1;
const first = await new Promise((res, rej) => {
  const c = net.connect(port, new URL(url).hostname);
  c.once('data', (d) => { c.destroy(); res(d); });
  c.on('error', rej);
});
assert.equal(first.readInt32LE(0), first.length - 4);
assert.equal(first[4], 5); // HELO (msg id 5, 1 byte)
console.log('ALLES OK');
