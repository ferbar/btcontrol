// Lokauswahl-Dialog holt beim Öffnen die Lokliste neu (GETLOCOS): eine später (über einen Proxy) dazugekommene Lok
// erscheint in der Liste, angehakte Loks bleiben angehakt, die aktuelle Lok bleibt markiert.
// Braucht: btserver mit 1 Lok (ws 3031) + statischen Webserver auf 8080 (control-web/). Der Test spiegelt eine 2. Lok erst ab dem 2. GETLOCOS vor.
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
(async () => {
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 390, height: 800 } });
  const errors = [];
  page.on('pageerror', (e) => errors.push(e.message));
  let getlocos = 0;
  await page.routeWebSocket('ws://127.0.0.1:3031/', (ws) => {
    const server = ws.connectToServer();
    ws.onMessage((m) => { if (JSON.parse(m).type === 'GETLOCOS') getlocos++; server.send(m); });
    server.onMessage((m) => {
      const j = JSON.parse(m);
      if (j.type === 'GETLOCOS_REPLY' && getlocos >= 2) j.info.push({ ...j.info[0], addr: j.info[0].addr + 1, name: 'neue Lok' });
      ws.send(JSON.stringify(j));
    });
  });
  await page.goto('http://127.0.0.1:8080/index.html?ws=ws://127.0.0.1:3031/');
  await page.waitForFunction(() => document.getElementById('status').textContent === 'verbunden', null, { timeout: 8000 });
  await page.waitForFunction(() => !document.getElementById('locoName').textContent.includes('–'), null, { timeout: 8000 });
  assert.equal(getlocos, 1);
  assert.equal(await page.locator('#miLoco').isDisabled(), false);   // auch bei nur einer Lok: es kann ja eine dazukommen
  await page.click('#menuBtn');
  await page.click('#miLoco');
  await page.waitForFunction(() => document.querySelectorAll('#locoList input').length === 2, null, { timeout: 5000 });
  assert.equal(getlocos, 2);
  assert.ok((await page.locator('#locoList .locoRow').nth(1).textContent()).includes('neue Lok'));
  assert.ok(await page.locator('#locoList .locoRow').nth(0).evaluate((e) => e.classList.contains('cur')));   // aktuelle Lok markiert
  await page.locator('#locoList input').nth(1).check();
  // erneut öffnen: wieder GETLOCOS, die Auswahl wird zurückgesetzt
  await page.click('#locoDlg [data-back]');
  await page.click('#miLoco');
  assert.equal(await page.locator('#locoList input').nth(1).isChecked(), false);
  await page.locator('#locoList .pick').nth(1).click();           // neue Lok wählen
  await page.waitForFunction(() => document.getElementById('locoName').textContent.includes('neue Lok'), null, { timeout: 5000 });
  assert.deepEqual(errors, []);
  console.log('LOCOS REFRESH OK, GETLOCOS:', getlocos);
  await browser.close();
})().catch((e) => { console.log('FEHLER', e); process.exit(1); });
