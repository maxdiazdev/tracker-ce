// Presses random pads and buttons and turns the knob, to find crashes. Usage: random_test.js [seed]
const fs = require('fs');
const os = require('os');
const path = require('path');
const { TestTracker, B, PAD, BUTTON, KNOB } = require('./harness.js');
const { writeWav } = require('./wav.js');

let seed = Number(process.argv[2] || 1);
const random = (n) => {
  seed = (Math.imul(seed, 1103515245) + 12345) & 0x7fffffff;
  return (seed >> 8) % n;
};

async function main() {
  const card = fs.mkdtempSync(path.join(os.tmpdir(), 'tracker-random-'));
  fs.mkdirSync(path.join(card, 'Samples'));
  writeWav(path.join(card, 'Samples/short.wav'), 1, (t) => 0.5 * Math.sin(2 * Math.PI * 441 * t));
  writeWav(path.join(card, 'Samples/long.wav'), 12, (t) => 0.5 * Math.sin(2 * Math.PI * 100 * t));
  const a = await TestTracker.create(card);
  const { engine } = a;
  a.run(2500);
  a.press(B.LOAD, B.DOWN, 0, B.DOWN, 1);
  a.run(400);
  a.press(B.DOWN, 1);
  a.run(400);

  let slowest = 0;
  const run = (ms) => {
    const end = performance.now() + ms;
    do {
      for (let i = 0; i < 3; i++) engine.audio(); // faster than real time
      const start = performance.now();
      engine.update();
      slowest = Math.max(slowest, performance.now() - start);
    } while (performance.now() < end);
  };
  const log = [];
  const act = (kind, index, state, value = 0) => {
    log.push([kind, index, state, value].join(' '));
    engine.input(kind, index, state, value);
  };
  const held = [];
  try {
    const end = performance.now() + 40000;
    while (performance.now() < end) {
      const what = random(10);
      if (what < 6) {
        const button = random(33);
        act(BUTTON, button, 1);
        run(8);
        if (random(8) === 0) held.push(button);
        else act(BUTTON, button, 0);
      } else if (what < 8) {
        const pad = random(48);
        act(PAD, pad, 1);
        run(8);
        act(PAD, pad, 0);
      } else {
        act(KNOB, 0, 0, random(21) - 10);
      }
      if (random(10) === 0) while (held.length) act(BUTTON, held.pop(), 0);
      run(random(5) === 0 ? 60 : 8);
    }
  } catch (e) {
    console.error(`crash after ${log.length} actions, the last ones:\n${log.slice(-20).join('\n')}\n${e.stack.slice(0, 1200)}`);
    process.exit(1);
  }
  const stats = a.stats();
  if (process.env.OUT) a.screen.save(path.join(process.env.OUT, `x_random${process.argv[2] || 1}.png`));
  console.log(`${log.length} random actions, no crash; slowest turn ${slowest.toFixed(1)} ms, ` +
    `${stats.frames} pictures, unknown display commands ${stats.unknown}`);
  process.exit(0);
}

main();
