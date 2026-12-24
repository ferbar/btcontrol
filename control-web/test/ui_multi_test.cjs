// Playwright Test: Lokliste (Checkbox | Bild | Name) + Mehrfachsteuerung gegen einen echten btserver
// mit conf/lokdef.csv.sample.
//
// Start: btserver mit lokdef.csv.sample auf WS port 3031 + `python3 -m http.server 8080` im control-web Verzeichnis
//   NODE_PATH=$(npm root -g) node ui_multi_test.cjs [screenshot-verzeichnis]
const { chromium } = require('playwright');
const assert = require('assert');

const S = process.argv[2] || '.';
const URL = 'http://127.0.0.1:8080/index.html?ws=ws://127.0.0.1:3031/';

// direkter Client am Server (zweiter Client, wie eine andere App): alle Loks / ein Command
function rpc(msg) {
  return new Promise((resolve, reject) => {
    const w = new WebSocket('ws://127.0.0.1:3031/');
    let n = 0;
    w.onmessage = (e) => {
      if (n++ === 0) { w.send(JSON.stringify(msg)); return; }   // erste Nachricht = HELO
      w.close();
      resolve(JSON.parse(e.data));
    };
    w.onerror = reject;
  });
}
const speedOf = async (addr) => (await rpc({ type: 'GETLOCOS' })).info.find((l) => l.addr === addr).speed;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
async function until(fn, what, ms = 4000) {
  const end = Date.now() + ms;
  for (;;) {
    const v = await fn();
    if (v) return v;
    if (Date.now() > end) throw new Error('timeout: ' + what);
    await sleep(100);
  }
}

(async () => {
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 390, height: 800 } });
  const errors = [];
  page.on('pageerror', (e) => errors.push(String(e)));
  await page.goto(URL);
  await page.waitForSelector('#funcs button', { timeout: 8000 });
  assert.equal(await page.textContent('#locoName'), 'lok3');   // erste Lok aus lokdef.csv.sample

  // ---- Liste: eine Zeile pro Lok, Bilder werden nachgeladen ----
  await page.click('#menuBtn');
  assert.equal(await page.locator('#miLoco').isDisabled(), false);
  await page.click('#miLoco');
  const rows = await page.locator('#locoList .locoRow').count();
  assert.equal(rows, 21, 'zeilen');
  assert.equal(await page.locator('#locoPick').isVisible(), false);          // nichts angehakt -> kein Button
  await page.waitForFunction(() => [...document.querySelectorAll('#locoList .thumb')].filter((i) => i.src.startsWith('data:image/png')).length >= 15, null, { timeout: 8000 });
  console.log('lokliste:', rows, 'zeilen, bilder geladen');
  await page.screenshot({ path: S + '/ui_m1_list.png' });

  const row = (addr) => page.locator('#locoList .locoRow', { hasText: `(${addr})` });
  // eine Lok angehakt: "Auswählen"
  await row(4).locator('input').check();
  assert.equal(await page.textContent('#locoPick'), 'Auswählen');
  // zwei: "Mehrfachsteuerung", die zuerst angehakte führt
  await row(621).locator('input').check();
  assert.equal(await page.textContent('#locoPick'), 'Mehrfachsteuerung');
  assert.match(await page.textContent('#locoHint'), /Führende Lok: Ge 4\/4 I \(605\)/);
  // wieder abhaken -> zurück auf "Auswählen"
  await row(621).locator('input').uncheck();
  assert.equal(await page.textContent('#locoPick'), 'Auswählen');
  await row(621).locator('input').check();
  await page.screenshot({ path: S + '/ui_m2_checked.png' });
  await page.click('#locoPick');
  assert.equal(await page.locator('#locoDlg').isVisible(), false);
  await page.waitForFunction(() => document.getElementById('locoName').textContent === 'Ge 4/4 I (605) + 1');
  console.log('mehrfachsteuerung:', await page.textContent('#locoName'));

  // ---- ACC_MULTI: beide Loks fahren gleich schnell ----
  await until(async () => (await speedOf(4)) === 1 || (await speedOf(4)) === -1, 'lok 4 steht');
  for (let i = 1; i <= 3; i++) {                                                // pro Klick ein Schritt (5): nach jedem Klick die Antwort abwarten
    await page.click('#faster');
    const pct = String(Math.round((5 * i / 255) * 100));                        // abwarten bis die Antwort im Browser angekommen ist (sonst: busy -> Klick verschluckt)
    await page.waitForFunction((p) => document.getElementById('speedVal').firstChild.textContent.trim() === p, pct);
    assert.equal(Math.abs(await speedOf(4)), 5 * i);
  }
  const s4 = await speedOf(4);
  const s621 = await speedOf(621);
  console.log('speed lok 4:', s4, '| lok 621:', s621);
  assert.equal(s4, s621);
  assert.equal(await page.locator('#dir').isDisabled(), true);                 // fährt -> keine Richtung wechseln

  // ---- BREAK_MULTI bis Stillstand, dann DIR_MULTI ----
  for (let i = 2; i >= 0; i--) {
    await page.click('#slower');
    const pct = String(Math.round((5 * i / 255) * 100));
    await page.waitForFunction((p) => document.getElementById('speedVal').firstChild.textContent.trim() === p, pct);
  }
  assert.equal(await page.locator('#slower').isDisabled(), true);   // bis Stillstand (dann sperrt der Button)
  await until(async () => Math.abs(await speedOf(4)) <= 1 && Math.abs(await speedOf(621)) <= 1, 'beide stehen');
  await page.waitForFunction(() => !document.getElementById('dir').disabled);
  const dir0 = Math.sign(await speedOf(4));
  await page.click('#dir');
  await until(async () => Math.sign(await speedOf(4)) === -dir0 && Math.sign(await speedOf(621)) === -dir0, 'richtung beider loks gedreht');
  console.log('richtung gedreht:', dir0, '->', -dir0, 'bei beiden');

  // ---- fährt nur ein Mitglied (anderer Client), darf die Richtung nicht gewechselt werden ----
  // (der zweite Client muss verbunden bleiben: beim Trennen macht der Server Notstop für die Loks die er gesteuert hat)
  const other = new WebSocket('ws://127.0.0.1:3031/');
  await new Promise((res, rej) => { other.onmessage = res; other.onerror = rej; });   // HELO
  other.send(JSON.stringify({ type: 'ACC', addr: 621 }));
  await page.waitForFunction(() => document.getElementById('dir').disabled, null, { timeout: 4000 });   // kommt per PING-Status
  console.log('richtung gesperrt solange 621 fährt');
  other.close();

  // ---- NOTSTOP = STOP_MULTI ----
  await page.click('#stop');
  await until(async () => Math.abs(await speedOf(4)) <= 1 && Math.abs(await speedOf(621)) <= 1, 'notstop beider loks');
  console.log('notstop: beide stehen');

  // ---- gemerkt: Seite neu laden -> wieder dieselbe Gruppe ----
  await page.reload();
  await page.waitForSelector('#funcs button', { timeout: 8000 });
  assert.equal(await page.textContent('#locoName'), 'Ge 4/4 I (605) + 1');
  console.log('gemerkt:', await page.textContent('#locoName'));
  await page.click('#menuBtn');
  await page.click('#miLoco');
  assert.equal(await page.locator('#locoList .locoRow.cur').count(), 2);       // beide Loks der Gruppe markiert
  await page.screenshot({ path: S + '/ui_m3_current.png' });

  // ---- Klick auf Name/Bild = genau diese Lok, Dialog zu ----
  await row(641).locator('.pick').click();
  assert.equal(await page.locator('#locoDlg').isVisible(), false);
  await page.waitForFunction(() => document.getElementById('locoName').textContent === 'Ge 4/4 III (641)');
  assert.equal(await page.textContent('#funcs button >> nth=0').then((t) => t.length > 0), true);
  console.log('einzelne lok:', await page.textContent('#locoName'));
  // wieder eine einzelne Lok -> normales ACC (nur diese Lok fährt)
  await page.click('#faster');
  await until(async () => Math.abs(await speedOf(641)) > 1, 'lok 641 fährt');
  assert.ok(Math.abs(await speedOf(4)) <= 1, 'lok 4 bleibt stehen');
  await page.click('#stop');
  await until(async () => Math.abs(await speedOf(641)) <= 1, 'lok 641 steht');

  console.log('JS-Fehler:', errors.length ? errors : 'keine');
  assert.equal(errors.length, 0);
  await browser.close();
  console.log('ALLES OK');
})().catch((e) => { console.error('FEHLER', e); process.exit(1); });
