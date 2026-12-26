// Wiederverbinden: (1) ein Verbindungsversuch der nie antwortet (Lok gerade neu gestartet, SYN verpufft) darf nicht ewig hängen,
// (2) nach dem Verbinden ist der Zustand der nur für die alte Verbindung galt zurückgesetzt (Lok-wechsel-Dialog ...).
// Kein btserver nötig: der Server wird per Playwright (routeWebSocket) gespielt. Nur der Webserver auf 8080 (siehe README).
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
(async () => {
  const browser = await chromium.launch();
  const page = await browser.newPage({ viewport: { width: 400, height: 900 } });
  const errors = [];
  page.on('pageerror', (e) => errors.push('pageerror: ' + e.message));
  let conns = 0, hang = 1, current = null;       // die ersten `hang` Verbindungen bekommen nie ein HELO
  const reply = (type, j) => {
    switch (type) {
      case 'GETLOCOS': return { info: [{ name: 'raspi-lok', addr: 3, imgname: '', speed: 0, functions: 0 }] };
      case 'GETFUNCTIONS': return { info: [{ name: 'lHeadlight', value: 0, imgname: '' }] };
      case 'POM': return { value: -1 };
      case 'BTSCAN': return { info: [{ addr: 'lok-b', name: 'Lok B' }] };
      case 'BTPUSH': return { rc: 1 };
      case 'STATUS': case 'ACC': case 'DEC': case 'STOP': case 'DIR': case 'SETFUNC': return { _type: 'STATUS_REPLY', info: [] };
      default: return {};
    }
  };
  await page.routeWebSocket('ws://127.0.0.1:3031/', (ws) => {
    const n = ++conns;
    current = ws;
    if (n <= hang) return;                        // Verbindung steht, aber der Server schweigt
    ws.send(JSON.stringify({ _type: 'HELO', name: 'mock', version: '1' }));
    ws.onMessage((m) => {
      const j = JSON.parse(m);
      const r = reply(j._type, j);
      ws.send(JSON.stringify({ _type: j._type + '_REPLY', ...r }));
    });
  });
  const t0 = Date.now();
  await page.goto('http://127.0.0.1:8080/index.html?ws=ws://127.0.0.1:3031/');
  await page.waitForSelector('#locoCard:not([hidden])', { timeout: 15000 });
  const took = Date.now() - t0;
  console.log('verbunden nach', took, 'ms, Verbindungsversuche:', conns);
  assert.ok(conns >= 2, 'der erste Versuch hat nie geantwortet');
  assert.ok(took < 12000, 'Timeout + Retry müssen deutlich unter einer Minute bleiben');

  // lok-wechsel: BTPUSH schicken, dann Verbindung kappen -> "Verbindung verloren"; Lok "bootet" und die Seite verbindet sich selbst
  await page.click('#menuBtn');
  await page.click('#miPush');
  await page.waitForSelector('#pushList .opt');
  await page.click('#pushList .opt');
  await page.click('#pushGo');
  await sleep(300);
  current.close({ code: 1006 });
  await page.waitForSelector('#lostDlg[open]');
  await page.waitForSelector('#locoCard:not([hidden])', { timeout: 15000 });
  assert.equal(await page.locator('#lostDlg').evaluate((d) => d.open), false, 'Popup schließt nach dem Wiederverbinden');
  // danach ist alles wieder bedienbar und der nächste Abbruch ist wieder ein normaler Abbruch (kein "Lok wechselt" Popup)
  await page.click('#menuBtn');
  await page.click('#miPush');
  await page.waitForSelector('#pushList .opt');
  assert.equal(await page.locator('#pushRescan').isDisabled(), false);
  assert.equal(await page.locator('#pushGo').isVisible(), false);       // noch nichts ausgewählt
  await page.keyboard.press('Escape');
  current.close({ code: 1006 });
  await page.waitForSelector('#locoCard:not([hidden])', { timeout: 15000 });
  assert.equal(await page.locator('#lostDlg').evaluate((d) => d.open), false);

  // Netz kommt zurück ("online"-Event): sofort neu verbinden, nicht erst nach dem Retry-Timer
  hang = conns + 1;                                // die nächste Verbindung schweigt wieder
  current.close({ code: 1006 });
  await page.waitForFunction(() => document.getElementById('status').textContent.includes('neuer Versuch') || !document.getElementById('headCard').hidden);
  console.log('status:', await page.textContent('#status'));
  hang = 0;
  const before = conns;
  await page.evaluate(() => window.dispatchEvent(new Event('online')));
  await page.waitForSelector('#locoCard:not([hidden])', { timeout: 10000 });
  console.log('verbindungen seit "online":', conns - before);
  assert.deepEqual(errors, []);
  console.log('RECONNECT TEST OK');
  await browser.close();
})().catch((e) => { console.error(e); process.exit(1); });
