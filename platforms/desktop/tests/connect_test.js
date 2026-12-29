// Connecting without Config on the Tracker+: the app calls over MIDI, and the Tracker+ enters and
// leaves Desktop Mode by itself. A copy of the Tracker code plays the Tracker+, as in link_test.js.
const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');

// The waits are long, so the clock runs faster
const realNow = performance.now.bind(performance);
const SPEED = 3;
performance.now = () => realNow() * SPEED;

const { TestTracker, B, PAD, BUTTON } = require('./harness.js');
const { CALL } = require('../app/link.js');

async function main() {
  const folder = fs.mkdtempSync(path.join(os.tmpdir(), 'tracker-connect-'));
  const device = await TestTracker.create(path.join(folder, 'device'));
  const toDevice = [];
  const app = await TestTracker.create(path.join(folder, 'mac'), { send: (b) => toDevice.push(...b) });
  const t = device.engine.t;
  const buffer = t._malloc(4096);

  // As the Mac's USB MIDI driver: packets of 3 bytes, the last one says how many it holds
  const call = (bytes = CALL) => {
    for (let i = 0; i < bytes.length; i += 3) {
      const part = bytes.slice(i, i + 3);
      const code = i + 3 < bytes.length ? 4 : 4 + part.length;
      t._td_link_midi((code | part[0] << 8 | (part[1] || 0) << 16 | (part[2] || 0) << 24) >>> 0);
      t._td_link_midi(0x0000F80F); // a MIDI clock in between
    }
  };
  let calls = true, appThere = true, lastCall = 0;
  // Outside Desktop Mode the port takes nothing: that is how the app's side sees whether it is there
  const portThere = () => { const n = t._td_link_write(buffer, 1); return n > 0; };
  const run = (ms, until = () => false) => {
    const end = performance.now() + ms;
    while (performance.now() < end && !until()) {
      if (calls && performance.now() - lastCall > 1000) {
        lastCall = performance.now();
        const there = portThere();
        if (appThere && there && !app.engine.portOpen) app.engine.portOpened();
        if (!there && app.engine.portOpen) app.engine.portClosed();
        if (!app.engine.portOpen) call();
      }
      while (toDevice.length) {
        const chunk = toDevice.slice(0, 512);
        t.HEAPU8.set(chunk, buffer);
        const taken = t._td_link_write(buffer, chunk.length);
        toDevice.splice(0, taken);
        if (!taken) { if (!portThere()) toDevice.length = 0; break; }
      }
      device.step();
      const n = t._td_link_read(buffer, 4096);
      if (n && appThere) app.engine.receive(t.HEAPU8.slice(buffer, buffer + n));
      app.step();
    }
  };
  const key = (index, ms = 80) => {
    device.engine.input(BUTTON, index, 1, 0); run(ms);
    device.engine.input(BUTTON, index, 0, 0); run(ms);
  };
  const connected = () => app.engine.connected;

  calls = false;
  run(4000);
  key(B.PATTERN);
  run(500);

  // Another message, or half of one, does nothing
  call([...CALL.slice(0, 5), 0x00, ...CALL.slice(6)]);
  call(CALL.slice(0, 6));
  run(300);
  assert(!portThere(), 'the wrong message was taken for a call');

  calls = true;
  // In use: Config (a firmware update starts there), playing, a held pad
  calls = false; key(B.CONFIG); calls = true;
  run(3000);
  assert(!portThere(), 'it left the Config screen');
  calls = false; key(B.PATTERN); key(B.PLAY); calls = true;
  run(3000);
  assert(!portThere(), 'it stopped a playing pattern');
  calls = false; key(B.PLAY);
  device.engine.input(PAD, 3, 1, 0); calls = true;
  run(2500);
  assert(!portThere(), 'it did not wait for a held pad');
  calls = false; device.engine.input(PAD, 3, 0, 0); run(300);
  console.log('waits while the Tracker+ is in use');

  // A note just written on the Tracker+
  const pattern = path.join(folder, 'device/Workspace/patterns/pattern_01.mtp');
  run(11000); // the last autosave is over
  const saved = fs.readFileSync(pattern);
  key(B.REC); device.pad(20); key(B.REC);
  run(300);
  const before = device.screen.pixels();

  calls = true;
  run(5000, connected);
  assert(connected(), 'it did not connect');
  run(1500);
  assert(device.screen.pixels().equals(app.screen.pixels()), 'the pictures differ');
  assert(!fs.readFileSync(pattern).equals(saved), 'the last changes were not saved');
  console.log('connected by itself, the work on the Tracker+ is saved');

  // The app closes: the Tracker+ goes back to where it was, and connects again when the app returns
  call(); // one that crossed with entering the mode
  appThere = false; calls = false;
  app.engine.portClosed(); toDevice.length = 0;
  run(12000);
  assert(!portThere(), 'it stayed in Desktop Mode without the app');
  key(B.PATTERN); run(500);
  assert(device.screen.pixels().equals(before), 'the Tracker+ is not where it was');
  appThere = calls = true;
  run(5000, connected);
  assert(connected(), 'it did not connect again');
  console.log('the app closed and came back');

  // Left with Shift + Config: it stays out until the app was away for a while
  device.engine.input(BUTTON, B.SHIFT, 1, 0); run(50);
  key(B.CONFIG, 600);
  device.engine.input(BUTTON, B.SHIFT, 0, 0);
  key(B.PATTERN);
  run(15000);
  assert(!portThere() && !connected(), 'it came back after Shift + Config');
  calls = false; run(10500); calls = true;
  run(5000, connected);
  assert(connected(), 'it did not connect after the app was away');
  console.log('stays out after Shift + Config, until the app was away');

  // An app that calls but never gets through, as when another program has the port
  appThere = false; app.engine.portClosed(); toDevice.length = 0;
  run(12000); // out; it had been connected, so it tries once more
  run(12000);
  run(5000);
  assert(!portThere(), 'it keeps going in and out');
  console.log('gives up when the app does not get through');
  fs.rmSync(folder, { recursive: true });
}

main().then(() => process.exit(0), (e) => { console.error(e.message); process.exit(1); });
