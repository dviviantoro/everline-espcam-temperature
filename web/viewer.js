'use strict';

// Live viewer over USB (Web Serial). The protocol is in src/serial_link.h.

const BAUD = 921600;  // must match SERIAL_BAUD in include/config.h

// Splits the serial stream into text lines and binary JPEG frames.
class BoardParser {
  constructor({ onFrame, onTemperature, onLine }) {
    Object.assign(this, { onFrame, onTemperature, onLine });
    this.decoder = new TextDecoder();
    this.reset();
  }

  reset() {
    this.text = [];
    this.frame = null;
  }

  push(chunk) {
    let i = 0;
    while (i < chunk.length) {
      if (this.frame) {
        const f = this.frame;
        const n = Math.min(chunk.length - i, f.data.length - f.filled);
        f.data.set(chunk.subarray(i, i + n), f.filled);
        f.filled += n;
        i += n;
        if (f.filled === f.data.length) this.finishFrame();
      } else {
        const byte = chunk[i++];
        if (byte !== 10) this.text.push(byte);
        if (byte === 10 || this.text.length >= 1000) this.finishLine();
      }
    }
  }

  finishLine() {
    const line = this.decoder.decode(new Uint8Array(this.text)).replace(/\r/g, '');
    this.text = [];
    let m;
    if ((m = line.match(/#JPG ([SMLX]) (\d+) (\d+)$/)) && m[2] > 0 && m[2] < 2e6) {
      this.frame = { tag: m[1], data: new Uint8Array(Number(m[2])), filled: 0, sum: Number(m[3]) };
    } else if ((m = line.match(/#TEMP (?:none|(-?[\d.]+) (-?[\d.]+))$/))) {
      this.onTemperature(m[1] ? { object: Number(m[1]), ambient: Number(m[2]) } : null);
    } else if ((m = line.match(/#ERR ([SMLX]) (.*)$/))) {
      this.onLine(`Camera: ${m[2]}`);
      this.onFrame(m[1], null);
    } else if (line) {
      this.onLine(line);
    }
  }

  finishFrame() {
    const { tag, data, sum } = this.frame;
    this.frame = null;
    let actual = 0;
    for (const byte of data) actual = (actual + byte) >>> 0;
    if (actual !== sum) this.onLine('(dropped a damaged frame)');
    this.onFrame(tag, actual === sum ? data : null);
  }
}

function startViewer() {
  const $ = id => document.getElementById(id);
  const sleep = ms => new Promise(resolve => setTimeout(resolve, ms));
  const jpegUrl = data => URL.createObjectURL(new Blob([data], { type: 'image/jpeg' }));

  let link = null;          // the open connection
  let reading = null;       // latest temperature, or null
  let wantCapture = false;
  let wantTest = false;
  let liveUrl = null;
  let frameTimes = [];
  const logLines = [];

  const setState = text => { $('state').textContent = text; };

  function log(line) {
    logLines.push(line);
    if (logLines.length > 300) logLines.shift();
    $('log').textContent = logLines.join('\n');
    $('log').scrollTop = $('log').scrollHeight;
  }

  function showFrame(data) {
    const old = liveUrl;
    liveUrl = jpegUrl(data);
    const img = $('live');
    img.onload = () => {
      const now = performance.now();
      frameTimes = [...frameTimes.filter(t => now - t < 3000), now];
      const span = (now - frameTimes[0]) / 1000;
      const fps = span > 0 ? ((frameTimes.length - 1) / span).toFixed(1) : '–';
      $('stats').textContent =
        `${img.naturalWidth}×${img.naturalHeight} · ${fps} fps · ${(data.length / 1024).toFixed(0)} KB`;
    };
    img.src = liveUrl;
    img.hidden = false;
    $('placeholder').hidden = true;
    if (old) URL.revokeObjectURL(old);
  }

  function addCapture(data) {
    const now = new Date();
    const two = n => String(n).padStart(2, '0');
    const time = `${two(now.getHours())}:${two(now.getMinutes())}:${two(now.getSeconds())}`;
    const date = `${now.getFullYear()}-${two(now.getMonth() + 1)}-${two(now.getDate())}`;
    const temp = reading ? `${reading.object.toFixed(1)} °C` : 'no temperature';
    const url = jpegUrl(data);

    const img = new Image();
    img.src = url;
    img.alt = `Capture at ${time}`;

    const save = document.createElement('a');
    save.href = url;
    save.download = `capture-${date}_${time.replace(/:/g, '-')}` +
      `${reading ? `_${reading.object.toFixed(1)}C` : ''}.jpg`;
    save.textContent = 'Save';

    const caption = document.createElement('span');
    caption.textContent = `${time} · ${temp}`;

    const item = document.createElement('li');
    item.append(img, caption, save);
    $('shots').prepend(item);
    $('noshots').hidden = true;

    while ($('shots').children.length > 12) {
      const last = $('shots').lastElementChild;
      URL.revokeObjectURL(last.querySelector('a').href);
      last.remove();
    }
  }

  function showTemperature(t) {
    reading = t;
    $('tobj').textContent = t ? t.object.toFixed(1) : '--.-';
    $('tamb').textContent = t ? `Sensor body ${t.ambient.toFixed(1)} °C` : 'No MLX90614 detected';
    $('marker').hidden = !t;
    if (t) $('marker').style.left = `${Math.min(100, Math.max(0, (t.object / 60) * 100))}%`;
  }

  // One request is outstanding at a time, so the board is never flooded.
  function request(me, command, key, timeout) {
    return new Promise(resolve => {
      let timer = null;
      const finish = value => {
        clearTimeout(timer);
        me.waiting = null;
        resolve(value);
      };
      timer = setTimeout(() => {
        me.parser.reset();  // forget a half-received frame
        finish(false);
      }, timeout);
      me.waiting = { key, finish };
      me.writer.write(new TextEncoder().encode(command)).catch(() => finish(false));
    });
  }

  function answer(me, key, ok) {
    if (me.waiting && me.waiting.key === key) me.waiting.finish(ok);
  }

  async function pollLoop(me) {
    let lastTemperature = 0;
    while (link === me) {
      if (wantTest) {
        wantTest = false;
        setState('Running self-test…');
        if (!(await request(me, 't', 'TEST', 90000)) && link === me) setState('Self-test did not finish');
        $('selftest').disabled = link !== me;
      } else if (wantCapture) {
        wantCapture = false;
        setState('Capturing…');
        if (await request(me, 'X', 'X', 20000)) setState('Connected');
        else setState('Capture failed, try again');
        $('capture').disabled = link !== me;
      } else if (Date.now() - lastTemperature >= 1000) {
        await request(me, 'T', 'T', 3000);
        lastTemperature = Date.now();
      } else {
        const size = $('size').value;
        if (!(await request(me, size, size, 6000))) await sleep(500);
      }
    }
  }

  async function readLoop(me) {
    while (link === me && me.port.readable) {
      me.reader = me.port.readable.getReader();
      try {
        for (;;) {
          const { value, done } = await me.reader.read();
          if (done) break;
          me.parser.push(value);
        }
      } catch (error) {
        // Framing errors are expected while the board prints its boot text at
        // another speed. A new reader carries on.
      } finally {
        me.reader.releaseLock();
      }
    }
    if (link === me) setTimeout(() => disconnect('Board unplugged'));
  }

  async function connect() {
    let port;
    try {
      port = await navigator.serial.requestPort();
    } catch (error) {
      return;  // the port picker was closed
    }
    try {
      await port.open({ baudRate: BAUD, bufferSize: 65536 });
    } catch (error) {
      setState('Port is busy. Close other serial monitors.');
      return;
    }
    // Release the reset and boot lines, otherwise the board may stay halted.
    await port.setSignals({ dataTerminalReady: false, requestToSend: false }).catch(() => {});

    const me = { port, writer: port.writable.getWriter(), reader: null, waiting: null };
    // Say "Connected" once, so it doesn't overwrite later messages.
    let heard = false;
    const alive = () => {
      if (!heard) setState('Connected');
      heard = true;
    };
    me.parser = new BoardParser({
      onFrame(tag, data) {
        if (data) {
          alive();
          if (tag === 'X') addCapture(data);
          else showFrame(data);
        }
        answer(me, tag, !!data);
      },
      onTemperature(t) {
        alive();
        showTemperature(t);
        answer(me, 'T', true);
      },
      onLine(line) {
        log(line);
        const result = line.match(/=== (\d+\/\d+ passed) ===/);
        if (result) {
          setState(`Self-test: ${result[1]}`);
          answer(me, 'TEST', true);
        }
      },
    });
    link = me;
    $('connect').textContent = 'Disconnect';
    $('capture').disabled = $('selftest').disabled = false;
    setState('Waiting for the board. Booting takes up to a minute.');
    me.done = readLoop(me);
    pollLoop(me);
  }

  async function disconnect(message = 'Not connected') {
    const me = link;
    if (!me) return;
    link = null;
    wantCapture = wantTest = false;
    if (me.waiting) me.waiting.finish(false);
    if (me.reader) await me.reader.cancel().catch(() => {});
    await me.done;
    me.writer.releaseLock();
    await me.port.close().catch(() => {});
    $('connect').textContent = 'Connect board';
    $('capture').disabled = $('selftest').disabled = true;
    setState(message);
  }

  if (!('serial' in navigator)) {
    $('connect').disabled = true;
    setState('This browser has no USB serial access. Use Chrome or Edge on a computer. ' +
      'In Brave, enable brave://flags/#brave-web-serial-api');
    return;
  }

  $('connect').onclick = () => (link ? disconnect() : connect());
  $('capture').onclick = () => {
    wantCapture = true;
    $('capture').disabled = true;
  };
  $('selftest').onclick = () => {
    wantTest = true;
    $('selftest').disabled = true;
    $('logbox').open = true;
  };
  // The installer needs the same port.
  document.querySelector('esp-web-install-button')
    .addEventListener('click', () => disconnect('Disconnected for flashing'), true);
}

if (typeof module !== 'undefined') module.exports = { BoardParser };
if (typeof document !== 'undefined') startViewer();
