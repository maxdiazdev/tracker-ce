// Starts the real app and uses it as a person would. Needs Playwright, and ELECTRON set to the
// Electron program when it is not in app/node_modules.
const assert = require('assert');
const { execFileSync } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { _electron } = require('playwright');
const { TestTracker, B, BUTTON, PAD } = require('./harness.js');

const appFolder = path.join(__dirname, '../app');

// A second copy of the Tracker code plays the Tracker+, behind a stand-in for the serial port
async function connectTracker(page, card, shot) {
  const device = await TestTracker.create(path.join(card, '../', path.basename(card) + '-device'));
  device.run(3500);
  device.press(B.CONFIG, B.DOWN, B.DOWN, B.DOWN, B.RIGHT, B.DOWN, B.DOWN, 7);
  const t = device.engine.t, buffer = t._malloc(4096);
  await page.evaluate(() => {
    window.sent = [];
    let feed;
    window.usePort({
      open: async () => {}, close: async () => {},
      readable: new ReadableStream({ start: (c) => { feed = c; } }),
      writable: new WritableStream({ write: (bytes) => { window.sent.push(...bytes); } }),
    });
    window.exchange = (bytes) => {
      if (bytes.length) feed.enqueue(new Uint8Array(bytes));
      return window.sent.splice(0);
    };
  });
  let toDevice = [];
  const run = async (ms) => {
    const end = performance.now() + ms;
    while (performance.now() < end) {
      while (toDevice.length) {
        const chunk = toDevice.slice(0, 4096);
        t.HEAPU8.set(chunk, buffer);
        const taken = t._td_link_write(buffer, chunk.length);
        toDevice = toDevice.slice(taken);
        if (!taken) break;
      }
      device.step();
      const n = t._td_link_read(buffer, 4096);
      toDevice.push(...await page.evaluate((b) => window.exchange(b), [...t.HEAPU8.slice(buffer, buffer + n)]));
    }
  };
  await run(3000);
  assert.match(await page.locator('#connection').textContent(), /connected \(firmware/);
  device.engine.input(BUTTON, B.PATTERN, 1, 0);
  await run(200);
  device.engine.input(BUTTON, B.PATTERN, 0, 0);
  device.engine.input(PAD, 14, 1, 0);
  await run(1000);
  await shot('app_connected');
  if (process.env.OUT) device.screen.save(path.join(process.env.OUT, 'x_app_device.png'));
  assert(device.engine.lights[14] > 0, 'the pad pressed on the Tracker+ is not lit');
  device.engine.input(PAD, 14, 0, 0);
  await run(300);
}

// The items of a menu as the Mac shows them, with those that macOS adds itself
function menuItems(pid, menu) {
  return execFileSync('osascript', ['-e', `tell application "System Events" to tell (first process whose unix id is ${pid})
    set frontmost to true
    get name of menu items of menu 1 of menu bar item "${menu}" of menu bar 1
  end tell`], { encoding: 'utf8', timeout: 30000 }).trim().split(', ');
}

async function main() {
  const card = fs.mkdtempSync(path.join(os.tmpdir(), 'tracker-card-'));
  const app = await _electron.launch({
    executablePath: process.env.ELECTRON || path.join(appFolder, 'node_modules/electron/dist/electron'),
    args: process.env.ELECTRON_PACKED ? [] : ['--no-sandbox', appFolder],
    env: { ...process.env, TRACKER_CARD: card },
  });
  const page = await app.firstWindow();
  const problems = [];
  page.on('console', (m) => ['error', 'warning'].includes(m.type()) && problems.push(m.text()));
  page.on('pageerror', (e) => problems.push(String(e)));
  const shot = (name) => process.env.OUT &&
    page.screenshot({ path: path.join(process.env.OUT, `x_${name}.png`) });

  await page.waitForFunction(() => document.body.dataset.started || !document.querySelector('#message').hidden);
  await page.waitForTimeout(4500);
  await shot('app');
  assert(await page.locator('#message').isHidden(), await page.locator('#message p').textContent());

  if (process.platform === 'darwin') {
    const view = menuItems(app.process().pid, 'View');
    assert.strictEqual(view.filter((name) => /full screen/i.test(name)).length, 1, `View menu: ${view}`);
  }

  await page.keyboard.press('ArrowDown', { delay: 60 });
  await page.keyboard.down('KeyQ');
  await page.waitForTimeout(300);
  await shot('app_pad');
  await page.keyboard.up('KeyQ');
  await page.getByText('Song', { exact: true }).click({ delay: 80 });
  await page.waitForTimeout(700);
  await shot('app_song');

  await connectTracker(page, card, shot);

  const text = await page.evaluate('results()');
  const stats = await page.evaluate('stats');
  console.log(text);
  assert.strictEqual(stats.unknown, 0);
  assert(stats.blocks > 1000, 'the sound clock is not running');
  assert.deepStrictEqual(problems, []);
  // write a note and close at once: it must be in the pattern file
  const pattern = path.join(card, 'Workspace/patterns/pattern_01.mtp');
  const before = fs.readFileSync(pattern);
  await page.keyboard.press('Enter', { delay: 60 });
  await page.keyboard.press('KeyT', { delay: 60 });
  await page.waitForTimeout(200);
  const closing = performance.now();
  await app.close();
  assert(!fs.readFileSync(pattern).equals(before), 'no save on closing');
  console.log(`saved and closed in ${Math.round(performance.now() - closing)} ms`);
  fs.rmSync(card, { recursive: true });
  console.log('app works');
}

main().then(() => process.exit(0), (e) => { console.error(e.message); process.exit(1); });
