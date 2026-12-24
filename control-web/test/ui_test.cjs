const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const S = process.argv[2] || '.'; // Verzeichnis für die Screenshots
(async () => {
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 420, height: 900 }, deviceScaleFactor: 2 });
  const errors = [];
  page.on('pageerror', (e) => errors.push('pageerror: ' + e.message));
  page.on('console', (m) => { if (m.type() === 'error') errors.push('console: ' + m.text()); });
  // kleiner TCP-Proxy 3041 -> btserver 3031, damit man die Verbindung kappen kann (Host-Header-Port egal, nur der Hostname wird geprüft)
  const net = require('node:net');
  const conns = new Set();
  const proxy = net.createServer((c) => {
    const u = net.connect(3031, '127.0.0.1');
    conns.add(c); conns.add(u);
    c.pipe(u); u.pipe(c);
    for (const x of [c, u]) { x.on('error', () => {}); x.on('close', () => { c.destroy(); u.destroy(); conns.delete(c); conns.delete(u); }); }
  });
  const startProxy = () => new Promise((r) => proxy.listen(3041, '127.0.0.1', r));
  const dropAll = () => { for (const c of conns) c.destroy(); };

  // 1. server (proxy) noch nicht da: fehlermeldung mit retry, kein notstop, nichts zu steuern
  await page.goto('http://127.0.0.1:8080/index.html?ws=ws://127.0.0.1:3041/');
  await page.waitForFunction(() => document.getElementById('status').classList.contains('err'));
  console.log('ohne server:', await page.textContent('#status'));
  assert.match(await page.textContent('#status'), /neuer Versuch/);
  assert.equal(await page.locator('#stop').isVisible(), false);
  assert.equal(await page.locator('#drive').isVisible(), false);
  assert.equal(await page.locator('#headCard').isVisible(), true);
  assert.equal(await page.locator('#connect').count(), 0);   // kein connect button / url feld mehr
  await page.screenshot({ path: S + '/ui_0_start.png' });

  // 2. server kommt -> verbindet automatisch
  await startProxy();
  await page.waitForSelector('#funcs button', { timeout: 8000 });   // retry nach <= 3 s
  assert.equal(await page.locator('#stop').isVisible(), true);   // notstop nur wenn verbunden
  assert.equal(await page.locator('#headCard').isVisible(), false);   // header nur wenn nicht verbunden
  assert.equal(await page.evaluate(() => localStorage.getItem('btcontrol.loco')), '3');   // lok gemerkt
  console.log('status:', await page.textContent('#status'));
  console.log('loko  :', await page.textContent('#locoName'), '| bild sichtbar:', await page.locator('#locoImgs img:visible').count());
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
  await page.waitForFunction(() => /\d+ \/ \d+ \/ \d+ ms/.test(document.getElementById('infoPing').textContent), null, { timeout: 5000 });
  console.log('ping:', await page.textContent('#infoPing'), '| balken:', await page.locator('#signal rect.on').count());
  assert.match(await page.getAttribute('#signal', 'aria-label'), /Ping Ø \d+ ms/);
  assert.equal(await page.locator('#signal rect.on').count(), 4);   // lokal ~1 ms = volle balken

  // kein "Richtung geht nur im Stillstand" Text mehr, kein Akku bei diesem Server (POM liefert -1)
  assert.equal(await page.locator('#dirHint').count(), 0);
  assert.equal(await page.locator('#batIcon').isVisible(), false);   // kein akku -> kein icon
  assert.equal(await page.locator('#infoBat').isVisible(), false);

  // finger bewegen beim halten: command läuft weiter (pointer capture + touch-action none)
  assert.equal(await page.$eval('#faster', (b) => getComputedStyle(b).touchAction), 'none');
  const pctNow = async () => parseInt(await page.textContent('#speedVal'));
  const p0 = await pctNow();
  const fb = await page.locator('#faster').boundingBox();
  await page.mouse.move(fb.x + fb.width / 2, fb.y + fb.height / 2);
  await page.mouse.down();
  await page.mouse.move(fb.x + fb.width / 2 + 120, fb.y + fb.height / 2 + 160, { steps: 8 });   // weit weg vom button
  await page.waitForTimeout(1000);
  await page.mouse.up();
  const p1 = await pctNow();
  console.log('halten + finger bewegen:', p0, '% =>', p1, '%');
  assert.ok(p1 - p0 >= 6, 'ACC wiederholt sich auch wenn der finger den button verlässt');
  await page.waitForTimeout(500);
  assert.equal(await pctNow(), p1, 'nach dem loslassen kein weiteres ACC');
  await page.click('#stop');

  // menü: lokauswahl/einstellungen/about
  await page.click('#menuBtn');
  assert.equal(await page.locator('#menu').isVisible(), true);
  assert.equal(await page.locator('#miLoco').isDisabled(), true);       // nur eine lok -> nichts auszuwählen
  assert.equal(await page.locator('#miSettings').isDisabled(), false);
  await page.screenshot({ path: S + '/ui_4_menu.png' });
  await page.click('#miSettings');
  assert.equal(await page.locator('#settingsDlg').isVisible(), true);
  assert.equal(await page.locator('#menu').isVisible(), false);
  assert.equal(await page.locator('#volRow').isVisible(), false);      // dieser server kennt keinen sound-CV
  assert.equal(await page.locator('#setNone').isVisible(), true);      // -> keine einstellungen
  await page.click('#settingsDlg [data-back]');
  assert.equal(await page.locator('#menu').isVisible(), true);
  await page.click('text=About');
  assert.equal(await page.locator('#aboutDlg').isVisible(), true);
  assert.match(await page.textContent('#infoServer'), /my bt server/);
  assert.match(await page.textContent('#infoUrl'), /^ws:\/\/127\.0\.0\.1:3041\/$/);
  assert.equal(await page.textContent('#infoHost'), '127.0.0.1');
  assert.equal(await page.getAttribute('#aboutDlg a[download]', 'href'), '/btcontrol.apk');
  assert.match(await page.getAttribute('#aboutDlg a[target]', 'href'), /github\.com\/ferbar\/btcontrol/);
  await page.screenshot({ path: S + '/ui_4b_about.png' });
  await page.click('#aboutDlg [data-close]');
  assert.equal(await page.locator('#aboutDlg').isVisible(), false);

  // 3. verbindung weg -> notstop weg, nach retry wieder verbunden (gleiche lok)
  dropAll();
  await page.waitForFunction(() => document.getElementById('status').textContent.includes('Verbindung getrennt'));
  console.log('getrennt:', await page.textContent('#status'));
  assert.equal(await page.locator('#stop').isVisible(), false);
  assert.equal(await page.locator('#drive').isVisible(), false);
  assert.equal(await page.locator('#headCard').isVisible(), true);   // getrennt: header mit meldung wieder da
  await page.waitForSelector('#funcs button', { timeout: 8000 });
  assert.equal(await page.locator('#stop').isVisible(), true);
  assert.equal((await page.textContent('#locoName')).trim(), 'raspi-lok');
  assert.equal(await page.textContent('#infoReconnects'), '1');   // 1 erfolgreicher reconnect
  assert.match(await page.textContent('#infoLastClose'), /Code 1006 \(abgebrochen/);
  console.log('reconnects:', await page.textContent('#infoReconnects'), '| letzter abbruch:', await page.textContent('#infoLastClose'));
  console.log('reconnect ok, status:', await page.textContent('#status'));

  // tab im hintergrund: verbindung kappen (server macht notstop), kein retry; sichtbar -> neu verbinden (zählt nicht als reconnect)
  for (let i = 0; i < 4; i++) await page.click('#faster');
  const spd = await page.evaluate(() => parseInt(document.getElementById('speedVal').textContent));
  assert.ok(spd > 0, 'lok fährt');
  const setHidden = (h) => page.evaluate((hidden) => {
    Object.defineProperty(document, 'hidden', { configurable: true, get: () => hidden });
    Object.defineProperty(document, 'visibilityState', { configurable: true, get: () => (hidden ? 'hidden' : 'visible') });
    document.dispatchEvent(new Event('visibilitychange'));
  }, h);
  await setHidden(true);
  await page.waitForFunction(() => document.getElementById('status').textContent.includes('pausiert'));
  assert.equal(await page.locator('#stop').isVisible(), false);
  assert.match(await page.textContent('#infoLastClose'), /Tab im Hintergrund/);
  // der server hat die lok gestoppt (speed +-1 = steht)
  const queryServerSpeed = () => new Promise((resolve, reject) => {
    const w = new WebSocket('ws://127.0.0.1:3031/');
    let n = 0;
    w.onmessage = (e) => { if (n++ === 0) w.send('{"_type":"GETLOCOS"}'); else { w.close(); resolve(JSON.parse(e.data).info[0].speed); } };
    w.onerror = reject;
  });
  let serverSpeed = 99;
  for (let i = 0; i < 15 && Math.abs(serverSpeed) > 1; i++) {   // thread-ende + notstop laufen asynchron im server
    await page.waitForTimeout(200);
    serverSpeed = await queryServerSpeed();
  }
  console.log('server speed nach tab-hintergrund:', serverSpeed);
  assert.ok(Math.abs(serverSpeed) <= 1, 'server hat notgestoppt');
  await page.waitForTimeout(4500);   // > RETRY_MS: es darf nicht neu verbunden werden
  assert.equal(conns.size, 0, 'kein reconnect im hintergrund');
  assert.ok((await page.textContent('#status')).includes('pausiert'));
  await setHidden(false);
  await page.waitForSelector('#funcs button', { timeout: 8000 });
  assert.equal(await page.textContent('#infoReconnects'), '1');   // unverändert
  console.log('tab wieder sichtbar: verbunden, reconnects', await page.textContent('#infoReconnects'));

  // akku: POM(cv=-20) -> cv 500, POM(cv=500) -> 204 von 255 = 80 %. (der echte server kennt hier keinen akku -> antworten werden umgeschrieben)
  const page2 = await browser.newPage({ viewport: { width: 390, height: 800 } });
  let stall = false;     // true: antworten vom server werden verschluckt
  const volSets = [];   // werte die der regler per POM setzt
  let mockWs = null;
  await page2.routeWebSocket('ws://127.0.0.1:3041/', (ws) => {
    mockWs = ws;
    const server = ws.connectToServer();
    const pending = [];   // POM requests - der server antwortet der reihe nach, wir tauschen nur den wert der antwort aus
    ws.onMessage((m) => {
      const j = JSON.parse(m);
      if (j._type === 'POM') { pending.push(j); if (j.cv === 266 && j.value !== -1) volSets.push(j.value); }
      server.send(m);
    });
    server.onMessage((m) => {
      if (stall) return;
      const j = JSON.parse(m);
      if (j._type === 'GETLOCOS_REPLY' && j.info.length === 1) {              // zweite lok vortäuschen (gleiche adresse, anderer name)
        j.info.push({ ...j.info[0], name: 'zweite Lok' });
        m = JSON.stringify(j);
      }
      if (j._type === 'POM_REPLY') {
        const q = pending.shift();
        if (q.cv === -20) j.value = 500;                                      // CV_CV_BAT -> cv 500
        else if (q.cv === 500) j.value = 204;                                 // 204/255 = 80 %
        else if (q.cv === -10) j.value = 266;                                 // CV_CV_SOUND_VOL -> cv 266
        else if (q.cv === 266) j.value = q.value === -1 ? 128 : q.value;      // lautstärke lesen / setzen
        m = JSON.stringify(j);
      }
      ws.send(m);
    });
  });
  await page2.goto('http://127.0.0.1:8080/index.html?ws=ws://127.0.0.1:3041/');
  await page2.waitForFunction(() => document.getElementById('batIcon').getAttribute('aria-label') === 'Akku 80 %', null, { timeout: 8000 });
  assert.equal(await page2.locator('#batIcon').isVisible(), true);
  assert.equal(await page2.$eval('#batIcon', (e) => e.dataset.q), 'good');
  assert.equal(await page2.getAttribute('#batLevel', 'height'), '19.2');   // 24 * 80 %
  console.log('akku-icon: Akku 80 %, füllhöhe', await page2.getAttribute('#batLevel', 'height'));
  await page2.screenshot({ path: S + '/ui_5_battery.png' });

  // menü button: fix rechts oben
  const mb = await page2.locator('#menuBtn').boundingBox();
  assert.equal(await page2.$eval('.topbar', (e) => getComputedStyle(e).position), 'fixed');
  assert.ok(mb.y <= 16 && 390 - (mb.x + mb.width) <= 16, 'menü button rechts oben: ' + JSON.stringify(mb));
  await page2.evaluate(() => window.scrollTo(0, 1000));
  assert.ok(Math.abs((await page2.locator('#menuBtn').boundingBox()).y - mb.y) < 1);   // bleibt beim scrollen

  // lokauswahl-dialog: 2 zeilen (checkbox, bild, text), aktuelle lok markiert, klick auf den text wählt die zweite und schließt den dialog
  await page2.click('#menuBtn');
  assert.equal(await page2.locator('#miLoco').isDisabled(), false);
  await page2.click('#miLoco');
  assert.equal(await page2.locator('.locoRow').count(), 2);
  assert.equal(await page2.locator('.locoRow').nth(0).getAttribute('class'), 'locoRow cur');
  assert.equal(await page2.locator('#locoPick').isVisible(), false);   // nichts angehakt -> kein button
  await page2.screenshot({ path: S + '/ui_5b_locodlg.png' });
  await page2.locator('.locoRow').nth(1).locator('.pick').click();
  await page2.waitForFunction(() => document.getElementById('locoName').textContent === 'zweite Lok');
  assert.equal(await page2.locator('#locoDlg').isVisible(), false);

  // lautstärke-regler in den lok-einstellungen: 128/255 = 50 %, ziehen setzt per POM(cv=266)
  await page2.click('#menuBtn');
  await page2.click('#miSettings');
  await page2.waitForFunction(() => !document.getElementById('volRow').hidden);
  assert.equal(await page2.inputValue('#vol'), '128');
  assert.equal(await page2.textContent('#volVal'), '50 %');
  await page2.locator('#vol').fill('200');
  await page2.waitForFunction(() => document.getElementById('volVal').textContent === '78 %');
  await page2.waitForTimeout(300);
  assert.equal(volSets[volSets.length - 1], 200);
  console.log('lautstärke gesetzt:', volSets.join(','));
  await page2.screenshot({ path: S + '/ui_6_menu_volume.png' });

  // vollbild (headless chromium kann das)
  await page2.click('#settingsDlg [data-back]');
  assert.equal(await page2.locator('#fsBtn').isVisible(), true);
  await page2.click('#fsBtn');
  await page2.waitForFunction(() => document.fullscreenElement !== null, null, { timeout: 3000 });
  console.log('vollbild: an');
  await page2.evaluate(() => document.exitFullscreen());
  await page2.click('#menuBtn');
  await page2.click('#miSettings');
  assert.equal(await page2.textContent('#infoBat'), '80 %');
  await page2.click('#settingsDlg [data-close]');

  // server antwortet nicht mehr -> nach 3 s: 0 balken, rot, "verloren"
  stall = true;
  await page2.waitForFunction(() => document.getElementById('signal').dataset.q === 'bad' && document.querySelectorAll('#signal rect.on').length === 0, null, { timeout: 9000 });
  console.log('ping ausgefallen:', await page2.textContent('#infoPing'));
  assert.match(await page2.textContent('#infoPing'), /verloren/);

  // server schließt mit code + begründung -> steht im info, danach reconnect (zählt 1)
  stall = false;
  mockWs.close({ code: 1011, reason: 'serverfehler im test' });
  await page2.waitForFunction(() => document.getElementById('infoLastClose').textContent.includes('1011'));
  console.log('abbruch mit grund:', await page2.textContent('#infoLastClose'));
  assert.match(await page2.textContent('#infoLastClose'), /Code 1011 \(Serverfehler\): serverfehler im test/);
  await page2.waitForFunction(() => document.getElementById('infoReconnects').textContent === '1', null, { timeout: 9000 });
  console.log('reconnects (page2):', await page2.textContent('#infoReconnects'));
  await page2.close();

  console.log('JS-Fehler:', errors.length ? errors : 'keine');
  assert.equal(errors.filter((e) => !e.includes('ERR_CONNECTION_REFUSED') && !e.includes('WebSocket')).length, 0);
  await browser.close();
  proxy.close();
  dropAll();
  console.log('ALLES OK');
})().catch((e) => { console.error('FEHLER', e); process.exit(1); });
