// Runs the Tracker code and keeps the window, the sound and the Tracker+ supplied.
// Used by the app (engineWorker.js) and by the tests, which run it in Node.
const { PROTOCOL_VERSION, MAX_DRAW_WORDS, FROM_TRACKER, TO_TRACKER, buildFrame, Parser } =
  require('./link.js');

const PAD = 0, BUTTON = 1, KNOB = 2;
const BLOCK = 128;               // samples made at a time
const PADS = 48;
const WINDOW = 0, TRACKER = 1;   // the two screens
const MAX_DRAWINGS = 3;          // sent and not yet answered: they fit the Tracker+'s 16 KB buffer
const DRAW_TIMEOUT_MS = 1000;
const PING_MS = 500;
const SILENT_MS = 3000;          // no message for this long: the Tracker+ is gone

class Engine {
  // tracker: the compiled Tracker code. on: { screen(words), lights(levels), send(bytes),
  // sound(samples), connection({ connected, version, error }) }
  constructor(tracker, folder, on) {
    this.t = tracker;
    this.on = on;
    this.words = tracker._malloc(MAX_DRAW_WORDS * 4);
    this.lights = new Uint8Array(PADS);
    this.parser = new Parser((type, payload) => this.onMessage(type, payload));
    this.portOpen = false;
    this.connected = false;
    this.drawings = 0;
    this.drawingNumber = 0;
    this.stats = { drawMs: 0, resyncs: 0, audioDelayUs: 0, damaged: 0 };

    const path = tracker.stringToNewUTF8(folder);
    tracker._td_init(path);
  }

  now() { return performance.now(); }

  //-------------------------------------------------- the Tracker's main loop
  // Returns 0, or 1 to quit and 2 to restart
  update(budgetMs = 1.5) {
    const end = this.now() + budgetMs;
    this.t._td_display_busy(this.connected && this.t._td_mirror_pending(TRACKER) > 0 ? 1 : 0);
    let state = 0;
    for (let i = 0; i < 300 && !state; i++) {
      state = this.t._td_update();
      if ((i & 7) === 7 && this.now() >= end) break;
    }
    this.sendWindow();
    this.updateLights();
    this.updateLink();
    return state;
  }

  // Finishes the work on the card folder before the app closes
  saveWork(timeoutMs = 4000) {
    const end = this.now() + timeoutMs;
    while (this.now() < end) {
      if (this.t._td_save_work()) return true;
      this.t._td_audio(0);
      this.t._td_update();
    }
    return false;
  }

  // The next 128 samples, stereo: valid until the next call
  audio() {
    const p = this.t._td_audio(0) >> 1;
    return this.t.HEAP16.subarray(p, p + BLOCK * 2);
  }

  input(kind, index, state, value) { this.t._td_input(kind, index, state, value); }
  releaseAll() { this.t._td_release_all(); }

  //-------------------------------------------------- screens and lights
  sendWindow() {
    for (let words; (words = this.take(WINDOW));) this.on.screen(words);
  }

  take(screen) { // whole commands, as many as fit one drawing
    const n = this.t._td_mirror_take(screen, this.words, MAX_DRAW_WORDS);
    return n ? this.t.HEAPU32.slice(this.words >> 2, (this.words >> 2) + n) : null;
  }

  updateLights() {
    const p = this.t._td_leds();
    const levels = this.t.HEAPU8.subarray(p, p + PADS);
    const pairs = [];
    for (let i = 0; i < PADS; i++) {
      if (levels[i] !== this.lights[i]) pairs.push(i, levels[i]);
    }
    if (!pairs.length) return;
    this.lights.set(levels);
    this.on.lights(this.lights);
    if (this.connected) this.send(TO_TRACKER.LIGHTS, pairs);
  }

  //-------------------------------------------------- the Tracker+
  portOpened() {
    this.portOpen = true;
    this.parser = new Parser((type, payload) => this.onMessage(type, payload));
    this.lastHello = 0;
  }

  portClosed() {
    this.portOpen = false;
    this.disconnect();
  }

  receive(bytes) { this.parser.push(bytes); }

  send(type, payload) { this.on.send(buildFrame(type, payload)); }

  disconnect(error) {
    if (this.connected) {
      this.connected = false;
      this.t._td_mirror_enable(TRACKER, 0);
      this.releaseAll();
    }
    this.on.connection({ connected: false, error });
  }

  resync() {
    this.drawings = 0;
    this.stats.resyncs++;
    this.t._td_mirror_enable(TRACKER, 1);
    const pairs = [];
    this.lights.forEach((level, pad) => pairs.push(pad, level));
    this.send(TO_TRACKER.LIGHTS, pairs);
  }

  updateLink() {
    if (!this.portOpen) return;
    const now = this.now();

    if (!this.connected) {
      if (now - this.lastHello > PING_MS) {
        this.lastHello = now;
        this.send(TO_TRACKER.HELLO);
      }
      return;
    }
    if (now - this.lastMessage > SILENT_MS) {
      this.disconnect();
      return;
    }
    if (now - this.lastPing > PING_MS) {
      this.lastPing = now;
      this.send(TO_TRACKER.PING, [0, 0, 0, 0]);
    }
    if (this.drawings && now - this.lastDrawing > DRAW_TIMEOUT_MS) {
      // a drawing was lost, so the Tracker+'s picture memory is not known any more
      this.lastDrawing = now;
      this.send(TO_TRACKER.HELLO);
    }
    while (this.drawings < MAX_DRAWINGS) {
      const words = this.take(TRACKER);
      if (!words) break;
      const payload = new Uint8Array(4 + words.length * 4);
      payload[0] = this.drawingNumber = (this.drawingNumber + 1) & 255;
      payload.set(new Uint8Array(words.buffer), 4);
      this.send(TO_TRACKER.DRAW, payload);
      this.drawings++;
      this.lastDrawing = now;
    }
  }

  onMessage(type, p) {
    this.lastMessage = this.now();
    const view = new DataView(p.buffer, p.byteOffset, p.length);
    switch (type) {
      case FROM_TRACKER.HELLO: {
        const version = new TextDecoder().decode(p.subarray(8));
        if (p[0] !== PROTOCOL_VERSION) {
          this.on.connection({ connected: false, error: 'version', version });
          return;
        }
        this.lastPing = 0;
        this.damaged = 0;
        this.connected = true;
        this.resync();
        this.on.connection({ connected: true, version });
        break;
      }
      case FROM_TRACKER.INPUT:
        // the Tracker code times its holds itself, so the Tracker+'s holds (state 2) are left out
        if (this.connected && !(p[0] !== KNOB && p[2] === 2)) {
          this.input(p[0], p[1], p[2], view.getInt16(4, true));
        }
        break;
      case FROM_TRACKER.PONG: {
        const damaged = view.getUint32(8, true);
        if (damaged !== this.damaged) {
          this.stats.damaged += damaged - this.damaged;
          this.damaged = damaged;
          if (this.connected) this.resync();
        }
        break;
      }
      case FROM_TRACKER.AUDIO_DELAY:
        this.stats.audioDelayUs = view.getUint32(0, true);
        break;
      case FROM_TRACKER.DRAW_DONE:
        if (this.drawings) this.drawings--;
        this.stats.drawMs = view.getUint32(4, true) / 1000;
        break;
    }
  }
}

module.exports = { Engine, BLOCK, PADS, PAD, BUTTON, KNOB };
