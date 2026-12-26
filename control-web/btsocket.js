// WebSocket-Transport für btcontrol: jede Nachricht ist ein JSON text frame
//   {"_type":"ACC","addr":3}  ->  {"_type":"STATUS_REPLY","info":[{"addr":3,"speed":5,"functions":9}]}
// Namen und Felder wie in bluetoothserver/protocol.dat. Binäre Felder (GETIMAGE_REPLY.img) sind base64.

export class BtSocket {
  /** @param {string} url z.b. 'ws://raspi-lok:3031/' */
  constructor(url) {
    this.url = url;
    this.onmessage = null;   // (msg) => void   für alles was nicht von request() abgeholt wird
    this.onclose = null;     // (CloseEvent) => void, e.reason = Begründung vom Server
    this.helo = null;        // erste message vom server
    this._waiting = [];      // {resolve,reject} - server antwortet immer genau 1x pro command (FIFO)
  }

  /** @param {number} timeoutMs so lange auf HELO warten (ein Verbindungsversuch ins Leere hängt sonst minutenlang) */
  /** @returns {Promise<object>} HELO message */
  connect(timeoutMs = 5000) {
    return new Promise((resolve, reject) => {
      const ws = (this.ws = new WebSocket(this.url));
      let opened = false;
      const timer = setTimeout(() => { reject(new Error('Zeitüberschreitung beim Verbinden')); try { ws.close(); } catch (_) {} }, timeoutMs);
      this._waiting.push({
        resolve: (helo) => {
          clearTimeout(timer);
          this.helo = helo;
          if (helo._type !== 'HELO') return reject(new Error('erste message ist ' + helo._type));
          resolve(helo);
        },
        reject: (e) => { clearTimeout(timer); reject(e); },
      });
      ws.onopen = () => { opened = true; };
      ws.onerror = () => { if (!opened) reject(new Error('WebSocket connect fehlgeschlagen: ' + this.url)); };   // (die _waiting-Einträge räumen den Timer ab)
      ws.onclose = (e) => {
        const err = new Error('connection closed (' + e.code + (e.reason ? ': ' + e.reason : '') + ')');
        for (const w of this._waiting.splice(0)) w.reject(err);
        if (this.onclose) this.onclose(e);
      };
      ws.onmessage = (e) => {
        let msg;
        try { msg = JSON.parse(e.data); } catch (err) { console.error('btsocket:', err); ws.close(1002); return; }
        const w = this._waiting.shift();
        if (w) w.resolve(msg); else if (this.onmessage) this.onmessage(msg);
      };
    });
  }

  send(type, fields) { this.ws.send(JSON.stringify({ _type: type, ...fields })); }

  /** command schicken + auf die (genau eine) Antwort warten */
  request(type, fields) {
    return new Promise((resolve, reject) => {
      this._waiting.push({ resolve, reject });
      this.send(type, fields);
    });
  }

  close(code, reason) { this.ws.close(code, reason); }
}
