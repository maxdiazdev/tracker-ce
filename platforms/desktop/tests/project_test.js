// Saves a project, starts the Tracker again, opens it and checks that nothing changed.
const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { TestTracker, B } = require('./harness.js');
const { writeWav } = require('./wav.js');

function readTree(folder, base = folder, out = {}) {
  for (const e of fs.readdirSync(folder, { withFileTypes: true })) {
    const full = path.join(folder, e.name);
    if (e.isDirectory()) readTree(full, base, out);
    else {
      const data = fs.readFileSync(full);
      // two unused bytes after the 14-byte header hold whatever was in memory
      if (/(project\.mt|\.pti)$/.test(e.name)) data.fill(0, 14, 16);
      if (e.name === 'project.mt') { // the same after the end of the project's name and folder
        for (const [from, to] of [[2064, 2097], [2097, 2319]]) data.fill(0, data.indexOf(0, from), to);
      }
      out[path.relative(base, full)] = data;
    }
  }
  return out;
}

async function main() {
  const card = fs.mkdtempSync(path.join(os.tmpdir(), 'tracker-project-'));
  fs.mkdirSync(path.join(card, 'Samples'));
  writeWav(path.join(card, 'Samples/kick.wav'), 0.3, (t) => 0.8 * Math.sin(2 * Math.PI * 60 * t));
  writeWav(path.join(card, 'Samples/loop.wav'), 20, (t) => 0.5 * Math.sin(2 * Math.PI * 441 * t));
  fs.writeFileSync(path.join(card, 'Samples/.DS_Store'), 'the Finder makes these');
  const shot = (a, name) => process.env.OUT && a.screen.save(path.join(process.env.OUT, `x_${name}.png`));

  let a = await TestTracker.create(card);
  a.run(3000);
  a.press(B.LOAD, B.DOWN, 0, B.DOWN, 1);
  a.run(400);
  a.press(B.DOWN, 1);
  a.run(400);
  shot(a, 'p_load');
  a.press(B.PATTERN, B.REC);
  for (const pad of [12, 15, 19, 24]) a.pad(pad);
  a.press(B.REC, B.UP, B.UP, B.UP, B.UP);
  a.run(400);
  const pattern = a.screen.pixels();
  shot(a, 'p_pattern');

  // without saving: the Tracker keeps its work in the Workspace folder
  assert(a.engine.saveWork());
  a = await TestTracker.create(card);
  a.run(3000);
  shot(a, 'p_restart');
  assert(a.screen.pixels().equals(pattern), 'work not saved by hand is gone after a restart');

  a.press(B.FILE, 4); // Save As
  a.run(300);
  a.press(7);         // here
  a.run(300);
  a.press(7);         // with the suggested name
  a.run(2000);
  const project = path.join(card, 'Projects/New Project');
  const saved = readTree(project);
  console.log('saved:', Object.keys(saved).join(', '));
  assert(saved['project.mt'] && saved['patterns/pattern_01.mtp']);
  assert.strictEqual(Object.keys(saved).filter((n) => n.endsWith('.pti')).length, 2);

  a.press(B.FILE, 0); // New Project
  a.run(500);
  shot(a, 'p_new');
  a.press(7);
  a.run(1500);
  a.press(B.PATTERN);
  a.run(400);
  shot(a, 'p_new2');
  assert(!a.screen.pixels().equals(pattern), 'the new project is not empty');

  a = await TestTracker.create(card);
  a.run(3000);
  a.press(B.FILE, 1); // Open
  a.run(400);
  a.press(B.DOWN);
  a.run(200);
  a.press(7);
  a.run(2500);
  a.press(B.PATTERN);
  a.run(400);
  shot(a, 'p_open');
  const name = 30; // the top line has the project's clock and instrument, so compare the rest
  assert(a.screen.pixels().subarray(800 * 4 * name).equals(pattern.subarray(800 * 4 * name)),
    'the opened pattern looks different');

  a.press(B.FILE, 3); // Save
  a.run(2000);
  const again = readTree(project);
  assert.deepStrictEqual(Object.keys(again), Object.keys(saved));
  for (const file of Object.keys(saved)) {
    if (!saved[file].equals(again[file])) {
      let count = 0, first = -1;
      saved[file].forEach((v, i) => { if (v !== again[file][i]) { count++; if (first < 0) first = i; } });
      console.log(`${file}: ${count} bytes differ, first at ${first}`);
      assert(false, 'opening and saving changed the project');
    }
  }
  fs.rmSync(card, { recursive: true });
  console.log('projects save, open and save again without a change');
}

main().then(() => process.exit(0), (e) => { console.error(e.message.slice(0, 500)); process.exit(1); });
