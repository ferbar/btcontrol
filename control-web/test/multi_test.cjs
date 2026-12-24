// Mehrfachsteuerung gegen den echten btserver (Port 3031) mit conf/lokdef.csv.sample
// Aufruf: NODE_PATH=$(npm root -g) node multi_test.cjs <screenshot-dir>
const { chromium } = require('playwright');
const assert = require('assert');
const S = process.argv[2] || '.';
const URL = 'http://127.0.0.1:8080/index.html?ws=ws://127.0.0.1:3031/';

// 2. client direkt am server: was ist wirklich eingestellt? (STATUS: speed 0 = +-1)
const queryLocos = () => new Promise((resolve, reject) => {
  const w = new WebSocket('ws://127.0.0.1:3031/');
  let n = 0;
  w.onmessage = (e) => { if (n++ === 0) w.send('{"type":"GETLOCOS"}'); else { w.close(); resolve(JSON.parse(e.data).info); } };
  w.onerror = reject;
});
const serverSpeed = async (addr) => (await queryLocos()).find((l) => l.addr === addr).speed;
const poll = async (fn, what, ms = 4000) => {
  const t0 = Date.now();
  for (;;) {
    const v = await fn();
    if (v) return v;
    if (Date.now() - t0 > ms) throw new Error('timeout: ' + what);
    await new Promise((r) => setTimeout(r, 150));
  }
};

(async () => {
  const locos = await queryLocos();
  console.log('loks am server:', locos.length, locos.map((l) => l.addr).join(','));
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 390, height: 800 } });
  const errors = [];
  page.on('pageerror', (e) => errors.push(String(e)));
  await page.goto(URL);
  await page.waitForSelector('#funcs button', { timeout: 8000 });
  assert.match(await page.textContent('#locoName'), /^lok3$/);        // erste lok der sample-datei

  // liste: alle loks, bilder kommen nach
  await page.click('#menuBtn');
  await page.click('#miLoco');
  assert.equal(await page.locator('.locoRow').count(), locos.length);
  await poll(async () => (await page.locator('.thumb[src]').count()) > 5, 'thumbnails');
  console.log('thumbnails geladen:', await page.locator('.thumb[src]').count());
  await page.screenshot({ path: S + '/multi_1_list.png' });

  // mehrfachauswahl: 4 (Ge 4/4 I) zuerst, dann 621 (Ge 4/4 II)
  const row = (addr) => page.locator('.locoRow', { hasText: `(${addr})` });
  await row(4).locator('input').check();
  assert.equal(await page.textContent('#locoPick'), 'Auswählen');
  await row(621).locator('input').check();
  assert.equal(await page.textContent('#locoPick'), 'Mehrfachsteuerung');
  assert.match(await page.textContent('#locoHint'), /Führende Lok: Ge 4\/4 I \(605\)/);
  await page.screenshot({ path: S + '/multi_2_picked.png' });
  await row(621).locator('input').uncheck();
  assert.equal(await page.textContent('#locoPick'), 'Auswählen');
  await row(621).locator('input').check();
  await page.click('#locoPick');
  assert.equal(await page.locator('#locoDlg').isVisible(), false);
  assert.equal(await page.textContent('#locoName'), 'Ge 4/4 I (605) + 1');
  // erste card: die bilder aller loks der gruppe (führende zuerst)
  await poll(async () => (await page.locator('#locoImgs img:visible').count()) === 2, 'zwei bilder in der card');
  assert.equal(await page.getAttribute('#locoImgs img >> nth=0', 'title'), 'Ge 4/4 I (605)');
  assert.equal(await page.getAttribute('#locoImgs img >> nth=1', 'title'), 'Ge 4/4 II (621)');
  await page.screenshot({ path: S + '/multi_2b_card.png' });

  // schneller: beide loks bekommen die gleiche geschwindigkeit (ACC_MULTI)
  for (let i = 0; i < 3; i++) await page.click('#faster');
  const s4 = await poll(async () => { const v = await serverSpeed(4); return Math.abs(v) > 1 && v; }, 'lok 4 fährt');
  const s621 = await serverSpeed(621);
  console.log('speed server: 4 =', s4, '| 621 =', s621);
  assert.equal(s621, s4);
  assert.equal(await page.locator('#dir').isDisabled(), true);       // fährt -> keine richtungsänderung
  await page.screenshot({ path: S + '/multi_3_driving.png' });

  // langsamer bis stand, dann richtung wechseln (DIR_MULTI) -> beide rückwärts
  for (let i = 0; i < 60 && !(await page.locator('#slower').isDisabled()); i++) {
    await page.click('#slower', { timeout: 500 }).catch(() => {});   // wird beim letzten schritt disabled
  }
  await poll(async () => (await serverSpeed(4)) === 1 && (await serverSpeed(621)) === 1, 'beide stehen (vorwärts)');
  await poll(async () => !(await page.locator('#dir').isDisabled()), 'dir button frei');
  await page.click('#dir');
  await poll(async () => (await serverSpeed(4)) === -1 && (await serverSpeed(621)) === -1, 'beide rückwärts');
  console.log('richtung: beide rückwärts');

  // notstop -> STOP_MULTI
  for (let i = 0; i < 3; i++) await page.click('#faster');
  await poll(async () => Math.abs(await serverSpeed(621)) > 1, '621 fährt');
  await page.click('#stop');
  await poll(async () => Math.abs(await serverSpeed(4)) <= 1 && Math.abs(await serverSpeed(621)) <= 1, 'beide notgestoppt');
  console.log('notstop: beide stehen');

  // gruppe wird gemerkt
  await page.reload();
  await page.waitForSelector('#funcs button', { timeout: 8000 });
  assert.equal(await page.textContent('#locoName'), 'Ge 4/4 I (605) + 1');

  // klick auf den text einer zeile wählt genau diese lok (aus der gruppe raus)
  await page.click('#menuBtn');
  await page.click('#miLoco');
  assert.equal(await page.locator('.locoRow.cur').count(), 2);       // beide aktuell markiert
  await row(41).locator('.pick').click();
  await poll(async () => (await page.textContent('#locoName')) === 'AbE 4/4 II', 'einzelne lok');
  await poll(async () => (await page.locator('#locoImgs img:visible').count()) === 1, 'wieder ein bild');
  assert.equal(await page.locator('#locoDlg').isVisible(), false);
  await page.click('#faster');                                       // einzelne lok -> ACC (nicht _MULTI), lok 4 bleibt stehen
  await poll(async () => Math.abs(await serverSpeed(41)) > 1, 'lok 41 fährt');
  assert.ok(Math.abs(await serverSpeed(4)) <= 1);
  await page.click('#stop');

  console.log('JS-Fehler:', errors.length ? errors : 'keine');
  assert.equal(errors.length, 0);
  await browser.close();
  console.log('MULTI OK');
})().catch((e) => { console.error('FEHLER', e); process.exit(1); });
