// "Mit anderer Lok verbinden": Menü -> BTSCAN -> Auswahl (Einfachauswahl) -> BTPUSH -> Verbindung bricht ab -> Popup "Verbindung verloren".
// Braucht: btserver mit 1 Lok (ws 3031) + statischen Webserver auf 8080 (control-web/). BTSCAN/BTPUSH gibt es im Server nur mit
// Bluetooth (INCL_BT), deshalb antwortet der Test selbst: die Antwort ersetzt die (STATUS_REPLY-)Antwort auf ein dafür an den Server
// geschicktes PING, so bleibt die Reihenfolge der Antworten (request/reply) erhalten.
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
(async () => {
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 390, height: 800 } });
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  let scans = 0, dropFirstScan = true, pushed = [], connections = 0;
  await page.routeWebSocket('ws://127.0.0.1:3031/', (ws) => {
    connections++;
    const server = ws.connectToServer();
    const rewrites = [];                                  // pro an den Server geschickter Nachricht: null = Antwort durchreichen
    ws.onMessage((m) => {
      const j = JSON.parse(m);
      if (j._type === 'BTSCAN') {
        scans++;
        if (dropFirstScan) { dropFirstScan = false; setTimeout(() => ws.close({ code: 1006 }), 50); return; }   // Scan stört den AP: Verbindung weg
        rewrites.push({ _type: 'BTSCAN_REPLY', info: [{ addr: 'btcontrol-hub', name: 'Hub-Lok' }, { addr: 'btcontrol-lok2', name: 'Lok 2' }] });
        server.send(JSON.stringify({ _type: 'PING' }));
      } else if (j._type === 'BTPUSH') {
        pushed.push(j);
        rewrites.push({ _type: 'BTPUSH_REPLY', rc: 1 });
        server.send(JSON.stringify({ _type: 'PING' }));
        setTimeout(() => ws.close({ code: 1006 }), 300);   // Lok schaltet den AP ab
      } else {
        rewrites.push(null);
        server.send(m);
      }
    });
    server.onMessage((m) => {
      const r = rewrites.shift();
      ws.send(r ? JSON.stringify(r) : m);
    });
  });
  await page.goto('http://127.0.0.1:8080/index.html?ws=ws://127.0.0.1:3031/');
  await page.waitForFunction(() => document.getElementById('status').textContent === 'verbunden', null, { timeout: 8000 });
  await page.waitForFunction(() => !document.getElementById('locoName').textContent.includes('–'), null, { timeout: 8000 });

  assert.equal(await page.locator('#miPush').isDisabled(), false);
  await page.click('#menuBtn');
  await page.click('#miPush');
  // 1. Scan: die Verbindung reißt ab -> der Dialog wartet auf den Reconnect und fragt noch einmal
  await page.waitForFunction(() => document.querySelectorAll('#pushList input[type=radio]').length === 2, null, { timeout: 20000 }).catch(async (e) => { console.log('DEBUG msg:', await page.locator('#pushMsg').textContent(), '| status:', await page.locator('#status').textContent(), '| scans', scans, 'conns', connections); throw e; });
  assert.ok(scans >= 2, 'zweiter BTSCAN nach dem Reconnect: ' + scans);
  assert.ok(connections >= 2);
  const names = await page.locator('#pushList .opt').allTextContents();
  assert.deepEqual(names, ['Hub-Lok (btcontrol-hub)', 'Lok 2 (btcontrol-lok2)']);
  assert.equal(await page.locator('#pushGo').isHidden(), true);      // erst nach der Auswahl
  // 2. Einfachauswahl: nur ein Radio kann gewählt sein
  await page.locator('#pushList input').nth(0).check();
  await page.locator('#pushList input').nth(1).check();
  assert.equal(await page.locator('#pushList input').nth(0).isChecked(), false);
  assert.equal((await page.locator('#pushGo').textContent()).trim(), 'Mit Lok 2 verbinden');
  if (process.argv[2]) await page.screenshot({ path: process.argv[2] + '/push_dlg.png' });   // optional: Ordner für Screenshots
  // 3. BTPUSH -> Verbindung bricht ab -> Popup
  await page.click('#pushGo');
  await page.waitForFunction(() => document.getElementById('lostDlg').open, null, { timeout: 5000 });
  assert.deepEqual(pushed.map((p) => p.addr), ['btcontrol-lok2']);
  if (process.argv[2]) await page.screenshot({ path: process.argv[2] + '/push_lost.png' });
  const txt = await page.locator('#lostText').textContent();
  assert.ok(txt.includes('Lok 2') && txt.includes('WLAN'), txt);
  assert.equal(await page.locator('#lostTitle').textContent(), 'Verbindung verloren');
  assert.equal(await page.locator('#pushDlg').evaluate((d) => d.open), false);
  // 4. der Reconnect läuft weiter, nach erfolgreicher Verbindung verschwindet das Popup wieder
  await page.waitForFunction(() => !document.getElementById('lostDlg').open, null, { timeout: 15000 });
  assert.deepEqual(errors, []);
  console.log('PUSH TEST OK  (scans:', scans, 'connections:', connections + ')');
  await browser.close();
})().catch((e) => { console.log('FEHLER', e); process.exit(1); });
