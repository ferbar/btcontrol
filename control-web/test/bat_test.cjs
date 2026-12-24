// Akku-Anzeige: Icon (Prozent), Tipp aufs Icon -> Zeile mit Spannung/Strom, Lok-Einstellungen zeigen sie auch.
// Voraussetzung: btserver auf Port 3031 (ws), Webserver auf 8080 (siehe README). Die POM-Antworten werden hier umgeschrieben (Akku-CV 500).
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const S = process.argv[2] || '.';
(async () => {
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 390, height: 800 }, deviceScaleFactor: 2 });
  const errors = [];
  page.on('pageerror', (e) => errors.push('pageerror: ' + e.message));
  const seenCvs = [];
  await page.routeWebSocket('ws://127.0.0.1:3031/', (ws) => {
    const server = ws.connectToServer();
    const pending = [];
    ws.onMessage((m) => {
      const j = JSON.parse(m);
      if (j._type === 'POM') { seenCvs.push(j.cv); pending.push(j); }
      server.send(m);
    });
    server.onMessage((m) => {
      const j = JSON.parse(m);
      if (j._type === 'POM_REPLY') {
        const q = pending.shift();
        if (q.cv === -20) j.value = 500;
        else if (q.cv === 500) j.value = 204;          // 80 %
        else if (q.cv === 501) j.value = 3920;         // mV
        else if (q.cv === 502) j.value = -85;          // mA
        m = JSON.stringify(j);
      }
      ws.send(m);
    });
  });
  await page.goto('http://127.0.0.1:8080/index.html?ws=ws://127.0.0.1:3031/');
  await page.waitForFunction(() => document.getElementById('batIcon').getAttribute('aria-label') === 'Akku 80 %', null, { timeout: 8000 });
  assert.equal(await page.locator('#batExt').isVisible(), false);
  assert.ok(!seenCvs.includes(501) && !seenCvs.includes(502), 'spannung/strom nur auf Wunsch abfragen');

  await page.click('#batIcon');                         // Tipp: Zeile an
  await page.waitForFunction(() => document.getElementById('batExt').textContent === '3,92 V · −85 mA', null, { timeout: 5000 });
  await page.screenshot({ path: S + '/bat_ext.png' });
  await page.click('#batIcon');                         // nochmal: Zeile aus
  assert.equal(await page.locator('#batExt').isVisible(), false);
  const n = seenCvs.length;
  await page.waitForTimeout(4000);                      // länger als BAT_EXT_MS: es darf nichts mehr nach 501/502 gefragt werden
  assert.ok(!seenCvs.slice(n).some((c) => c === 501 || c === 502), 'nach dem Ausschalten keine Abfragen mehr');

  await page.click('#menuBtn');                         // Lok-Einstellungen: Zeile "Spannung / Strom"
  await page.click('#miSettings');
  await page.waitForFunction(() => document.getElementById('infoBatExt').textContent === '3,92 V · −85 mA', null, { timeout: 5000 });
  assert.equal(await page.locator('#infoBatExt').isVisible(), true);
  await page.screenshot({ path: S + '/bat_settings.png' });
  assert.deepEqual(errors, []);
  console.log('BAT TEST OK', seenCvs.filter((c) => c > 500).length, 'abfragen 501/502');
  await browser.close();
})().catch((e) => { console.error(e); process.exit(1); });
