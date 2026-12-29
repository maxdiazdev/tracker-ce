// The whole chain without hardware: one copy of the Tracker code plays the Tracker+ in Desktop
// Mode, another one is the Mac app. Bytes go through the real protocol on both sides.
const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { TestTracker, B, PAD, BUTTON, KNOB } = require('./harness.js');

const CHUNK = 512;

async function main() {
  const folder = fs.mkdtempSync(path.join(os.tmpdir(), 'tracker-link-'));
  const device = await TestTracker.create(path.join(folder, 'device'));
  const toDevice = [];
  const connection = [];
  const app = await TestTracker.create(path.join(folder, 'mac'), {
    send: (bytes) => toDevice.push(...bytes),
    connection: (c) => connection.push(c),
  });

  const t = device.engine.t;
  const buffer = t._malloc(4096);
  let damage = 0, sentBytes = 0;
  const step = () => {
    while (toDevice.length) {
      const chunk = toDevice.slice(0, CHUNK);
      if (damage) { chunk[7] ^= 0xff; damage--; }
      t.HEAPU8.set(chunk, buffer);
      const taken = t._td_link_write(buffer, chunk.length);
      toDevice.splice(0, taken);
      sentBytes += taken;
      if (!taken) break; // its buffer is full, as over USB
    }
    device.step();
    const n = t._td_link_read(buffer, 4096);
    if (n) app.engine.receive(t.HEAPU8.slice(buffer, buffer + n));
    app.step();
  };
  const run = (ms) => { const end = performance.now() + ms; while (performance.now() < end) step(); };
  const deviceKey = (kind, index, ms = 80) => {
    device.engine.input(kind, index, 1, 0); run(ms);
    device.engine.input(kind, index, 0, 0); run(ms);
  };
  const same = (what) => {
    const a = app.screen.pixels(), b = device.screen.pixels();
    if (process.env.OUT) {
      app.screen.save(path.join(process.env.OUT, `x_${what}_mac.png`));
      device.screen.save(path.join(process.env.OUT, `x_${what}_device.png`));
    }
    let different = 0;
    for (let i = 0; i < a.length; i += 4) {
      if (a.readUInt32LE(i) !== b.readUInt32LE(i)) different++;
    }
    assert.strictEqual(different, 0, `${what}: ${different} pixels differ`);
    console.log('same picture on both:', what);
  };

  device.run(3500);
  app.run(3500);
  // the Tracker+ uses another font than the Mac: Config > General > Display font
  device.press(B.CONFIG, B.DOWN, B.RIGHT, B.DOWN, B.DOWN, B.DOWN, 7, B.DOWN, 7, B.PATTERN);
  device.run(500);
  const before = device.screen.pixels();
  assert(!before.equals(app.screen.pixels()), 'the font did not change');
  // Config > USB > Desktop Mode
  device.press(B.CONFIG, B.LEFT, B.DOWN, B.DOWN, B.RIGHT, B.DOWN, B.DOWN, 7);
  device.run(400);
  const waiting = device.screen.pixels();

  app.engine.portOpened();
  run(1500);
  assert(app.engine.connected);
  same('pattern');

  sentBytes = 0;
  let frames = app.stats().frames;
  deviceKey(BUTTON, B.DOWN, 1000);
  frames = app.stats().frames - frames;
  run(300);
  same('moved');
  console.log(`holding Down: ${frames} pictures, ${Math.round(sentBytes / frames)} bytes each`);

  for (const [name, button] of [['config', B.CONFIG], ['load', B.LOAD], ['song', B.SONG],
    ['performance', B.PERFORMANCE], ['pattern again', B.PATTERN]]) {
    deviceKey(BUTTON, button);
    run(400);
    same(name.replace(' ', '_'));
  }
  device.engine.input(KNOB, 0, 0, 3);
  run(400);
  same('knob');

  // lights: a held pad lights up on both sides
  device.engine.input(PAD, 20, 1, 0);
  run(500);
  assert.deepStrictEqual([...device.engine.lights], [...app.engine.lights]);
  assert(app.engine.lights.some((l) => l > 0), 'no pad is lit');
  console.log('same lights on both:', [...app.engine.lights].filter((l) => l).length, 'lit');
  device.engine.input(PAD, 20, 0, 0);
  run(500);

  if (process.env.OUT) app.screen.save(path.join(process.env.OUT, 'x_pad.png'));

  // damaged messages: the picture is right again shortly after
  damage = 3;
  deviceKey(BUTTON, B.CONFIG);
  deviceKey(BUTTON, B.SONG);
  run(2500);
  same('after_damage');
  assert(app.engine.stats.resyncs > 1);

  // the app goes away: the waiting screen returns after 3 s
  const send = app.engine.on.send;
  app.engine.on.send = () => {};
  run(3600);
  assert(device.screen.pixels().equals(waiting), 'no waiting screen');
  app.engine.portClosed();
  app.engine.on.send = send;
  app.engine.portOpened();
  run(1500);
  same('reconnected');

  // leave Desktop Mode: Shift + Config
  device.engine.input(BUTTON, B.SHIFT, 1, 0);
  run(50);
  deviceKey(BUTTON, B.CONFIG, 600);
  device.engine.input(BUTTON, B.SHIFT, 0, 0);
  app.engine.portClosed();
  device.run(300);
  device.press(B.PATTERN);
  device.run(500);
  if (process.env.OUT) device.screen.save(path.join(process.env.OUT, 'x_left.png'));
  assert(device.screen.pixels().equals(before), 'the Tracker+ looks different after leaving');
  console.log('the Tracker+ is back to normal');
  assert.strictEqual(app.stats().unknown, 0);
  assert.strictEqual(connection.filter((c) => c.connected).length >= 2, true);
  fs.rmSync(folder, { recursive: true });
}

main().then(() => process.exit(0), (e) => { console.error(e.message); process.exit(1); });
