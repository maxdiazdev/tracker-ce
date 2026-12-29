// Loads, plays, edits and reopens samples that are far bigger than the Tracker+'s memory (60 MB).
const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { TestTracker, B, PAD } = require('./harness.js');

const RATE = 44100;
const MB = 1024 * 1024;

// Writes a stereo file with one tone in the first half and another in the second half
function writeLong(file, minutes, first, second) {
  const frames = minutes * 60 * RATE;
  const head = Buffer.alloc(44);
  head.write('RIFF', 0); head.writeUInt32LE(36 + frames * 4, 4); head.write('WAVEfmt ', 8);
  head.writeUInt32LE(16, 16); head.writeUInt16LE(1, 20); head.writeUInt16LE(2, 22);
  head.writeUInt32LE(RATE, 24); head.writeUInt32LE(RATE * 4, 28); head.writeUInt16LE(4, 32);
  head.writeUInt16LE(16, 34); head.write('data', 36); head.writeUInt32LE(frames * 4, 40);
  const f = fs.openSync(file, 'w');
  fs.writeSync(f, head);
  if (first) {
    const second1 = [first, second].map((hz) => { // whole numbers of Hz, so a second repeats
      const b = Buffer.alloc(RATE * 4);
      for (let i = 0; i < RATE; i++) {
        const v = Math.round(16000 * Math.sin((2 * Math.PI * hz * i) / RATE));
        b.writeInt16LE(v, i * 4); b.writeInt16LE(v, i * 4 + 2);
      }
      return b;
    });
    for (let s = 0; s < minutes * 60; s++) fs.writeSync(f, second1[s < minutes * 30 ? 0 : 1]);
  } else {
    fs.ftruncateSync(f, 44 + frames * 4); // silence that takes no room on the disk
  }
  fs.closeSync(f);
}

function pitch(stereo) { // from the times the wave goes up through zero
  let first = -1, last = 0, count = 0;
  for (let i = 2; i < stereo.length; i += 2) {
    if (stereo[i - 2] < 0 && stereo[i] >= 0) { if (first < 0) first = i; else count++; last = i; }
  }
  return count / ((last - first) / 2 / RATE);
}

async function main() {
  const card = fs.mkdtempSync(path.join(os.tmpdir(), 'tracker-memory-'));
  try {
    fs.mkdirSync(path.join(card, 'Samples'));
    const sample = (name) => path.join(card, 'Samples', name);
    writeLong(sample('1 ten minutes.wav'), 10, 441, 882);
    writeLong(sample('2 four minutes.wav'), 4, 300, 600);
    writeLong(sample('3 two hours.wav'), 120);
    const instrument = (n) => path.join(card, `Workspace/instruments/instrument_0${n}.pti`);
    const shot = (a, name) => process.env.OUT && a.screen.save(path.join(process.env.OUT, `x_m_${name}.png`));

    let a = await TestTracker.create(card);
    const until = (what, done, ms = 20000) => {
      const end = performance.now() + ms;
      while (!done()) { assert(performance.now() < end, `${what} takes too long`); a.run(100); }
    };
    const size = (n) => (fs.existsSync(instrument(n)) ? fs.statSync(instrument(n)).size : 0);
    a.run(3000);
    a.press(B.LOAD, B.DOWN, 0, B.DOWN);
    a.run(300);
    shot(a, 'loader');

    const start = performance.now();
    a.press(1);
    until('loading 10 minutes', () => size(1) > 100 * MB);
    console.log(`10 minutes of stereo (101 MB) loaded in ${((performance.now() - start) / 1000).toFixed(1)} s`);
    a.run(1000);
    a.press(B.DOWN, 1);
    until('loading 4 minutes', () => size(2) > 40 * MB);
    a.run(1000);
    a.press(B.DOWN, 1); // more than there is room for
    a.run(300);
    shot(a, 'too_much');
    a.run(3000);
    assert.strictEqual(size(3), 0, 'two hours should be refused');

    const play = (n) => {
      a.press(B.PATTERN, B.INSTRUMENT); a.pad(n - 1); a.press(B.NOTE); a.run(100);
      a.record();
      a.engine.input(PAD, 12, 1, 0);
      a.run(2500); // past the part that is kept in memory
      a.engine.input(PAD, 12, 0, 0);
      const sound = a.recorded();
      a.press(B.PLAY, B.PLAY);
      a.run(200);
      return pitch(sound.subarray(RATE * 2 * 1.5));
    };
    const near = (value, wanted, what) => {
      console.log(`${what}: ${value.toFixed(1)} Hz`);
      assert(Math.abs(value - wanted) < 2, `${what} should be ${wanted} Hz`);
    };
    near(play(2), 300, '4 minutes');
    near(play(1), 441, '10 minutes');

    // Sample Editor: the Tracker+ can edit up to 44 s
    a.press(B.EDITOR);
    a.run(500);
    a.press(7, 7, 7, 5); // the list of effects, down to Reverse, Apply
    a.run(4000);
    shot(a, 'reversed');
    a.press(B.PATTERN); // saves
    a.run(4000);
    shot(a, 'saved');
    near(play(1), 882, '10 minutes, reversed');

    assert(a.engine.saveWork());
    a = await TestTracker.create(card);
    a.run(4000);
    near(play(1), 882, '10 minutes, reversed, after a restart');
    console.log('memory in use:', Math.round(process.memoryUsage().rss / MB), 'MB');
    assert.strictEqual(a.stats().unknown, 0);
    console.log('big samples work');
  } finally {
    fs.rmSync(card, { recursive: true });
  }
}

main().then(() => process.exit(0), (e) => { console.error(e.message); process.exit(1); });
