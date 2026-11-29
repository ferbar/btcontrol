const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const S = process.argv[2] || '.'; // Verzeichnis für die Screenshots
(async () => {
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 420, height: 900 }, deviceScaleFactor: 2 });
  const errors = [];
  page.on('pageerror', (e) => errors.push('pageerror: ' + e.message));
  page.on('console', (m) => { if (m.type() === 'error') errors.push('console: ' + m.text()); });
  await page.goto('http://127.0.0.1:8080/index.html');
  assert.equal(await page.inputValue('#url'), 'ws://127.0.0.1:3031/');
  assert.equal(await page.locator('#stop').isDisabled(), true);
  await page.screenshot({ path: S + '/ui_0_start.png' });

  await page.click('#connect');
  await page.waitForSelector('#funcs button');
  console.log('status:', await page.textContent('#status'));
  console.log('loko  :', await page.textContent('#locoName'), '| bild sichtbar:', await page.locator('#locoImg').isVisible());
  const funcs = await page.$$eval('#funcs button', (bs) => bs.map((b) => `${b.dataset.nr}:${b.textContent.trim()}[${b.getAttribute('aria-pressed')}]`));
  console.log('funktionen:', funcs.join(' | '));
  assert.equal(funcs.length, 5);                   // 10 slots, 5 leere ausgeblendet
  assert.ok(funcs[0].includes('Headlight') && funcs[0].endsWith('[true]'));        // F0 immer an
  assert.ok(funcs.some((f) => f.includes('Sound ein/aus') && f.endsWith('[true]'))); // "=1" startwert
  await page.screenshot({ path: S + '/ui_1_connected.png' });

  // schneller: 3 klicks -> 15 von 255 = 6 %
  for (let i = 0; i < 3; i++) { await page.click('#faster'); await page.waitForTimeout(80); }
  await page.waitForFunction(() => document.getElementById('speedVal').textContent.startsWith('6'));
  console.log('nach 3x schneller:', (await page.textContent('#speedVal')).trim(), '| dir disabled:', await page.locator('#dir').isDisabled());
  assert.equal(await page.locator('#dir').isDisabled(), true);

  // halten: 1s gedrückt -> mehrere schritte
  const box = await page.locator('#faster').boundingBox();
  await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2);
  await page.mouse.down(); await page.waitForTimeout(1100); await page.mouse.up();
  const pct = parseInt(await page.textContent('#speedVal'));
  console.log('nach 1,1s halten:', pct, '%');
  assert.ok(pct >= 15 && pct <= 25);
  await page.screenshot({ path: S + '/ui_2_driving.png' });

  // funktion toggeln (Pfeife)
  const pfeife = page.locator('#funcs button', { hasText: 'sPfeife' }).or(page.locator('#funcs button', { hasText: 'Pfeife' }));
  await pfeife.first().click();
  await page.waitForFunction(() => [...document.querySelectorAll('#funcs button')].find((b) => b.textContent.includes('Pfeife')).getAttribute('aria-pressed') === 'true');
  console.log('Pfeife an');
  await pfeife.first().click();
  await page.waitForFunction(() => [...document.querySelectorAll('#funcs button')].find((b) => b.textContent.includes('Pfeife')).getAttribute('aria-pressed') === 'false');
  console.log('Pfeife aus');

  // notstop
  await page.click('#stop');
  await page.waitForFunction(() => document.getElementById('speedVal').textContent.startsWith('0'));
  assert.equal(await page.locator('#dir').isDisabled(), false);
  console.log('NOTSTOP -> 0 %, Richtung wieder frei');

  // richtung wechseln
  const before = await page.textContent('#dir');
  await page.click('#dir');
  await page.waitForFunction((b) => document.getElementById('dir').textContent !== b, before);
  console.log('Richtung:', before.trim(), '=>', (await page.textContent('#dir')).trim());
  await page.screenshot({ path: S + '/ui_3_reverse.png' });

  // ping läuft + verbindung hält länger als 1 ping
  await page.waitForTimeout(2500);
  console.log('ping:', await page.textContent('#ping'));
  assert.match(await page.textContent('#ping'), /Ping \d+ ms/);

  // trennen
  await page.click('#connect');
  assert.equal(await page.textContent('#connect'), 'Verbinden');
  assert.equal(await page.locator('#drive').isVisible(), false);
  // und wieder verbinden
  await page.click('#connect');
  await page.waitForSelector('#funcs button');
  console.log('reconnect ok, status:', await page.textContent('#status'));
  await page.click('#connect');

  // falsche adresse -> fehlermeldung
  await page.fill('#url', 'ws://127.0.0.1:3999/');
  await page.click('#connect');
  await page.waitForFunction(() => document.getElementById('status').classList.contains('err'));
  console.log('falscher port:', await page.textContent('#status'));

  console.log('JS-Fehler:', errors.length ? errors : 'keine');
  assert.equal(errors.filter((e) => !e.includes('ERR_CONNECTION_REFUSED') && !e.includes('WebSocket')).length, 0);
  await browser.close();
  console.log('ALLES OK');
})().catch((e) => { console.error('FEHLER', e); process.exit(1); });
