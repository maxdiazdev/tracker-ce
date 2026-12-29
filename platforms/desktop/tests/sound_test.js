// Loads samples the way a person does, plays pads and a pattern, and measures the sound.
const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { TestTracker, B, PAD, BUTTON } = require('./harness.js');
const { writeWav, RATE } = require('./wav.js');

const left = (stereo) => stereo.filter((_v, i) => i % 2 === 0);

function level(samples, frequency) {
  let s = 0, c = 0;
  samples.forEach((v, i) => {
    const window = 0.5 - 0.5 * Math.cos((2 * Math.PI * i) / samples.length);
    s += v * window * Math.sin((2 * Math.PI * frequency * i) / RATE);
    c += v * window * Math.cos((2 * Math.PI * frequency * i) / RATE);
  });
  return (4 * Math.hypot(s, c)) / samples.length;
}

function pitch(samples) { // the strongest frequency
  let best = 0, at = 0;
  for (let f = 60; f < 1500; f += 1) {
    const v = level(samples, f);
    if (v > best) { best = v; at = f; }
  }
  return at;
}

async function main() {
  const card = fs.mkdtempSync(path.join(os.tmpdir(), 'tracker-sound-'));
  fs.mkdirSync(path.join(card, 'Samples'));
  const sine = (t) => 0.5 * Math.sin(2 * Math.PI * 441 * t);
  writeWav(path.join(card, 'Samples/1 click.wav'), 0.02, (_t, i) => (i < 400 ? 0.8 : 0));
  writeWav(path.join(card, 'Samples/2 short.wav'), 2, sine);
  writeWav(path.join(card, 'Samples/3 long.wav'), 30, sine); // long samples are streamed from disk
  const a = await TestTracker.create(card);
  a.run(3000);
  a.press(B.LOAD, B.DOWN, 0, B.DOWN); // into the folder, to the first sample
  for (let i = 0; i < 3; i++) { a.press(1); a.run(500); a.press(B.DOWN); }
  assert.deepStrictEqual(fs.readdirSync(path.join(card, 'Workspace/instruments')).sort(),
    ['instrument_01.pti', 'instrument_02.pti', 'instrument_03.pti']);

  // after Instr. a pad chooses the instrument, after Note the pads play it
  const choose = (n) => { a.press(B.INSTRUMENT); a.pad(n - 1); a.press(B.NOTE); a.run(100); };
  const note = (pad) => {
    a.record();
    a.engine.input(PAD, pad, 1, 0);
    a.run(400);
    a.engine.input(PAD, pad, 0, 0);
    const sound = left(a.recorded());
    a.run(100);
    a.press(B.PLAY, B.PLAY); // stops the sound
    a.run(200);
    return sound.slice(4410, 4410 + 8820);
  };
  a.press(B.PATTERN);
  a.run(300);

  let normal;
  for (const instrument of [2, 3]) {
    choose(instrument);
    const played = note(12);
    normal = level(played, 441);
    assert(Math.abs(pitch(played) - 441) <= 1, `instrument ${instrument} plays ${pitch(played)} Hz`);
    assert(normal > 7500 && normal < 8500, `instrument ${instrument}: level ${normal}`);
    assert(level(played, 1000) < 10, 'not a clean tone');
    assert(Math.abs(pitch(note(24)) - 220.5) <= 1, 'an octave lower');
  }
  console.log('short and long samples play at the right pitch, clean');

  // Master: volume bar down and up again
  a.press(B.MASTER);
  a.run(200);
  a.hold(BUTTON, 0);
  for (let i = 0; i < 10; i++) a.turn(-1);
  a.release(BUTTON, 0);
  a.press(B.PATTERN);
  a.run(200);
  const quiet = level(note(12), 441);
  console.log('volume 10 steps down:', (20 * Math.log10(quiet / normal)).toFixed(1), 'dB');
  assert(quiet < normal * 0.7 && quiet > normal * 0.2);

  // a click on steps 1, 5, 9 ... of the pattern: 130 BPM, so 461.5 ms apart
  choose(1);
  a.press(B.REC);
  for (let step = 1; step <= 32; step += 4) {
    a.pad(12); // writes the note and moves one step on
    a.press(B.DOWN, B.DOWN, B.DOWN);
  }
  a.press(B.REC);
  a.run(300);
  if (process.env.OUT) a.screen.save(path.join(process.env.OUT, 'x_steps.png'));
  a.record();
  a.press(B.PLAY);
  a.run(5000);
  const song = left(a.recorded());
  a.press(B.PLAY);
  const clicks = [];
  for (let i = 0; i < song.length; i++) {
    if (Math.abs(song[i]) > 1000) { clicks.push(i); i += 4410; }
  }
  const gaps = clicks.slice(1).map((v, i) => (v - clicks[i]) / 44.1);
  console.log('clicks apart (ms):', gaps.map((g) => g.toFixed(2)).join(' '));
  assert(gaps.length >= 8);
  // the Tracker starts notes at the start of a block of 128 samples, 2.9 ms
  assert(gaps.every((g) => Math.abs(g - 60000 / 130) <= 3), 'the pattern is not in time');
  const average = (clicks[clicks.length - 1] - clicks[0]) / gaps.length / 44.1;
  assert(Math.abs(average - 60000 / 130) < 0.4, `average ${average}`);

  assert.strictEqual(a.stats().unknown, 0);
  fs.rmSync(card, { recursive: true });
  console.log('sound works');
}

main().then(() => process.exit(0), (e) => { console.error(e.message); process.exit(1); });
