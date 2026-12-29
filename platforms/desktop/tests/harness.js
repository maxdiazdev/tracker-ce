// Runs the Tracker code without a window: press things, save the screen as a picture.
const fs = require('fs');
const path = require('path');
const zlib = require('zlib');
const { Engine, BLOCK, PAD, BUTTON, KNOB } = require('../app/engine.js');

const build = path.resolve(process.env.BUILD || path.join(__dirname, '../build'));

const B = {
  PARAMS: 8, PERFORMANCE: 9, FILE: 10, CONFIG: 11, MASTER: 12, LOAD: 13, PLAYBACK: 14, EDITOR: 15,
  RECORDER: 16, SONG: 17, NOTE: 18, INSTRUMENT: 19, FX2: 20, FX1: 21, PATTERN: 22, PLAY: 23,
  COPY: 24, INSERT: 25, UP: 26, DELETE: 27, REC: 28, SHIFT: 29, LEFT: 30, DOWN: 31, RIGHT: 32,
};

class Screen {
  static async create() {
    const s = new Screen();
    s.m = await require(path.join(build, 'screen.js'))();
    s.pictures = 0;
    return s;
  }
  run(words) {
    const buffer = this.m._sc_buffer() >> 2;
    this.m.HEAPU32.set(words, buffer);
    const p = this.m._sc_run(words.length);
    if (p) { this.at = p; this.pictures++; }
  }
  pixels() { return Buffer.from(this.m.HEAPU8.slice(this.at, this.at + 800 * 480 * 4)); }
  save(file) { fs.writeFileSync(file, png(this.pixels(), 800, 480)); }
}

class TestTracker {
  static async create(folder, on = {}) {
    fs.mkdirSync(folder, { recursive: true });
    const a = new TestTracker();
    a.screen = await Screen.create();
    a.samples = [];
    const t = await require(path.join(build, 'tracker.js'))();
    a.engine = new Engine(t, path.resolve(folder), {
      screen: (words) => a.screen.run(words), lights() {}, send() {}, connection() {}, ...on });
    a.blocks = 0;
    a.soundStart = performance.now();
    return a;
  }
  step() { // sound in real time, as on the Tracker
    const due = (performance.now() - this.soundStart) * 44.1 / BLOCK;
    if (due - this.blocks > 100) this.blocks = Math.floor(due); // a long load: the sound stopped
    for (; this.blocks < due; this.blocks++) {
      const block = this.engine.audio();
      if (this.recording) this.samples.push(block.slice());
    }
    return this.engine.update();
  }
  run(ms) {
    const end = performance.now() + ms;
    while (performance.now() < end) this.step();
  }
  hold(kind, index) { this.engine.input(kind, index, 1, 0); this.run(50); }
  release(kind, index) { this.engine.input(kind, index, 0, 0); this.run(50); }
  press(...indexes) { for (const i of indexes) { this.hold(BUTTON, i); this.release(BUTTON, i); } }
  pad(index) { this.hold(PAD, index); this.release(PAD, index); }
  turn(steps) { this.engine.input(KNOB, 0, 0, steps); this.run(50); }
  record() { this.samples = []; this.recording = true; }
  recorded() {
    this.recording = false;
    const out = new Int16Array(this.samples.length * BLOCK * 2);
    this.samples.forEach((b, i) => out.set(b, i * BLOCK * 2));
    return out;
  }
  stats() {
    const t = this.engine.t;
    return { frames: t._td_stat(0), unknown: t._td_stat(1), longest: t._td_stat(2) };
  }
}

function png(rgba, width, height) {
  const chunk = (type, data) => {
    const body = Buffer.concat([Buffer.from(type), data]);
    const out = Buffer.alloc(body.length + 8);
    out.writeUInt32BE(data.length, 0);
    body.copy(out, 4);
    out.writeUInt32BE(zlib.crc32(body), body.length + 4);
    return out;
  };
  const head = Buffer.alloc(13);
  head.writeUInt32BE(width, 0);
  head.writeUInt32BE(height, 4);
  head.set([8, 6, 0, 0, 0], 8);
  const rows = Buffer.alloc(height * (width * 4 + 1));
  for (let y = 0; y < height; y++) {
    rgba.copy(rows, y * (width * 4 + 1) + 1, y * width * 4, (y + 1) * width * 4);
  }
  return Buffer.concat([Buffer.from('89504e470d0a1a0a', 'hex'), chunk('IHDR', head),
    chunk('IDAT', zlib.deflateSync(rows)), chunk('IEND', Buffer.alloc(0))]);
}

module.exports = { TestTracker, Screen, png, PAD, BUTTON, KNOB, B, build };
