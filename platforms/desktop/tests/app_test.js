// Starts the real app and uses it as a person would. Needs Playwright, and ELECTRON set to the
// Electron program when it is not in app/node_modules.
const assert = require('assert');
const { execFileSync, spawn } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { _electron } = require('playwright');
const { TestTracker, B, BUTTON, PAD } = require('./harness.js');
const { CALL } = require('../app/link.js');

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

// The Versions panel: compares, and copies the app's firmware to a stand-in for the SD card
async function checkVersions(app, page, volumes, shot) {
  const openPanel = () => app.evaluate(({ BrowserWindow }) =>
    BrowserWindow.getAllWindows()[0].webContents.send('menu', 'versions'));
  const state = () => page.locator('#versionState').textContent();
  await openPanel();
  await page.locator('#versions').waitFor();
  assert.match(await state(), /They match/); // the stand-in Tracker+ is built from the same commit
  assert(await page.locator('#steps').isHidden());
  await shot('app_versions');

  await page.evaluate(() => { connection.version = 'fd78fb9'; showConnection(); });
  assert.match(await state(), /different firmware/);
  assert.match(await page.locator('#connection').textContent(), /click here/);

  const { file, firmware } = await page.evaluate('versions');
  if (!file && !process.env.ELECTRON_PACKED) {
    console.log('no firmware in this build: copying it is not tested');
  } else {
    assert.strictEqual(file, `TrackerPlus_CE_${firmware}.ptf`);
    await page.locator('#update').click();
    await page.getByText('Waiting for the SD card').waitFor();
    fs.mkdirSync(path.join(volumes, 'Backup/Projects'), { recursive: true }); // not a Tracker card
    fs.mkdirSync(path.join(volumes, 'TRACKER/Workspace'), { recursive: true });
    fs.mkdirSync(path.join(volumes, 'TRACKER/Firmware'));
    await page.getByText('Copy to TRACKER').waitFor();
    assert.strictEqual(await page.locator('#cards button').count(), 1);
    await shot('app_update');
    await page.getByText('Copy to TRACKER').click();
    await page.getByText('Copied').waitFor();
    assert.deepStrictEqual(fs.readdirSync(path.join(volumes, 'TRACKER/Firmware')), [file]);
    const copy = fs.readFileSync(path.join(volumes, 'TRACKER/Firmware', file));
    const included = await page.evaluate((name) => [...require('fs').readFileSync(
      require('path').join(decodeURIComponent(location.pathname), '../engine/firmware', name)).subarray(0, 64)], file);
    assert(copy.length > 1e6 && copy.subarray(0, 64).equals(Buffer.from(included)));
    await shot('app_copied');
    console.log('firmware copied to the card:', file);
  }
  await page.keyboard.press('Escape');
  assert(await page.locator('#versions').isHidden());
}

// Tracker > Sound Output, with a made-up list of outputs
async function checkSound(app, page) {
  const choose = (choice) => app.evaluate(({ Menu }, id) =>
    Menu.getApplicationMenu().getMenuItemById(id).click(), `sound-${choice}`);
  const checked = () => app.evaluate(({ Menu }) => ['sound-tracker', 'sound-mac'].filter((id) =>
    Menu.getApplicationMenu().getMenuItemById(id).checked).join());
  const plug = (...names) => page.evaluate((labels) => {
    navigator.mediaDevices.enumerateDevices = async () => labels.map((label, i) =>
      ({ kind: 'audiooutput', label, deviceId: i ? label : 'default' }));
    navigator.mediaDevices.dispatchEvent(new Event('devicechange'));
  }, names);
  const playsOn = async (output) => {
    await page.waitForFunction((o) => window.output === o, output, { timeout: 5000 }).catch(async () =>
      assert.fail(`sound on '${await page.evaluate('window.output')}', not '${output}'`));
    await page.getByText(`Sound: ${output || 'this computer'}`, { exact: true }).waitFor({ timeout: 5000 });
  };
  await page.evaluate(() => {
    window.realOutputs = navigator.mediaDevices.enumerateDevices;
    window.realSink = sound.setSinkId;
    sound.setSinkId = async (id) => { window.output = id; };
  });
  const speakers = 'MacBook Speakers (Built-in)', tracker = 'Tracker Plus';
  assert.strictEqual(await checked(), 'sound-tracker');
  await plug(`Default - ${speakers}`, speakers, tracker);
  await playsOn(tracker);
  await choose('mac');
  await playsOn('');
  assert.strictEqual(await checked(), 'sound-mac');
  await plug(`Default - ${tracker}`, tracker, 'Monitor', speakers); // the Mac itself plays on the Tracker+
  await playsOn(speakers);
  await choose('tracker');
  await playsOn(tracker);
  await plug(`Default - ${speakers}`, speakers); // unplugged
  await playsOn('');
  await choose('mac');
  const settings = await app.evaluate(({ app: a }) => a.getPath('userData'));
  assert.strictEqual(JSON.parse(fs.readFileSync(path.join(settings, 'settings.json'))).sound, 'mac');
  await choose('tracker');
  await page.evaluate(() => {
    navigator.mediaDevices.enumerateDevices = window.realOutputs;
    sound.setSinkId = window.realSink;
    return chooseOutput();
  });
  console.log('sound output: Tracker+ and Mac chosen');
}

// The app calls a Tracker+ outside Desktop Mode through the Mac's real MIDI system
async function checkCall(page) {
  const status = page.locator('#connection');
  assert.match(await status.textContent(), /Plug it in/);
  const program = path.join(fs.mkdtempSync(path.join(os.tmpdir(), 'tracker-midi-')), 'midi_tracker');
  execFileSync('cc', ['-w', '-o', program, path.join(__dirname, 'midi_tracker.c'),
    '-framework', 'CoreMIDI', '-framework', 'CoreFoundation']);
  const tracker = spawn(program);
  let heard = '';
  tracker.stdout.on('data', (text) => { heard += text; });
  await page.getByText('Connecting to the Tracker+').waitFor({ timeout: 15000 });
  await page.waitForTimeout(2500);
  tracker.kill();
  const lines = heard.trim().split('\n').map((line) => line.trim());
  assert.strictEqual(lines[0], 'ready');
  const message = Buffer.from(CALL).toString('hex').match(/../g).join(' ');
  assert(lines.length >= 3 && lines.slice(1).every((line) => line === message), `MIDI: ${heard}`);
  await page.getByText('Plug it in').waitFor({ timeout: 15000 });
  console.log('::notice::the app called the Tracker+ over MIDI:', lines[1]);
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
  const volumes = fs.mkdtempSync(path.join(os.tmpdir(), 'tracker-volumes-'));
  const app = await _electron.launch({
    executablePath: process.env.ELECTRON || path.join(appFolder, 'node_modules/electron/dist/electron'),
    args: process.env.ELECTRON_PACKED ? [] : ['--no-sandbox', appFolder],
    env: { ...process.env, TRACKER_CARD: card, TRACKER_VOLUMES: volumes },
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

  await checkSound(app, page);
  if (process.platform === 'darwin') await checkCall(page);
  await connectTracker(page, card, shot);

  await checkVersions(app, page, volumes, shot);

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
  fs.rmSync(volumes, { recursive: true });
  console.log('app works');
}

main().then(() => process.exit(0), (e) => { console.error(e.message); process.exit(1); });
