const { ipcRenderer, clipboard } = require('electron');
const { createRing } = require('./ring.js');
const { CALL } = require('./link.js');

const PAD = 0, BUTTON = 1, KNOB = 2;
const TRACKER = { usbVendorId: 0x16d0, usbProductId: 0x1119 };
const $ = (id) => document.getElementById(id);

// The 25 buttons beside the pads, as on the Tracker+: buttons 8 to 32
const NAMES = ['Params', 'Perform', 'File', 'Config', 'Master', 'Sample Loader', 'Sample Playback',
  'Sample Editor', 'Sample Recorder', 'Song', 'Note', 'Instr.', 'FX 2', 'FX 1', 'Pattern',
  'Play', 'Copy', 'Insert', 'Up', 'Delete', 'Rec', 'Shift', 'Left', 'Down', 'Right'];

// Computer keys
const KEYS = {
  Space: 23, ShiftLeft: 29, ShiftRight: 29, ArrowUp: 26, ArrowDown: 31, ArrowLeft: 30, ArrowRight: 32,
  Backspace: 27, Enter: 28,
  F1: 0, F2: 1, F3: 2, F4: 3, F5: 4, F6: 5, F7: 6, F8: 7,
};
const PAD_ROWS = [
  ['Digit1', 'Digit2', 'Digit3', 'Digit4', 'Digit5', 'Digit6', 'Digit7', 'Digit8', 'Digit9', 'Digit0', 'Minus', 'Equal'],
  ['KeyQ', 'KeyW', 'KeyE', 'KeyR', 'KeyT', 'KeyY', 'KeyU', 'KeyI', 'KeyO', 'KeyP', 'BracketLeft', 'BracketRight'],
  ['KeyA', 'KeyS', 'KeyD', 'KeyF', 'KeyG', 'KeyH', 'KeyJ', 'KeyK', 'KeyL', 'Semicolon', 'Quote', 'Backslash'],
  ['KeyZ', 'KeyX', 'KeyC', 'KeyV', 'KeyB', 'KeyN', 'KeyM', 'Comma', 'Period', 'Slash'],
];

const engine = new Worker('engineWorker.js');
let failed = false;
let stats = {}, connection = {}, soundName = '';

function showMessage(text) {
  failed = true;
  $('message').hidden = false;
  $('message').firstElementChild.textContent = text;
}
$('message').lastElementChild.onclick = () => location.reload();

// Saves the work in progress first. then: 'restart' or 'quit'
function leave(then) {
  if (failed) then === 'quit' ? ipcRenderer.send('quit') : location.reload();
  else engine.postMessage({ type: 'leave', then });
}

//-------------------------------------------------- buttons, pads and knob
const elements = new Map(); // "kind:index" -> its key in the window

function press(kind, index, down) {
  engine.postMessage({ type: 'input', kind, index, state: down ? 1 : 0 });
  const element = elements.get(`${kind}:${index}`);
  if (element) element.classList.toggle('down', down);
}

function addKey(parent, kind, index, name) {
  const key = document.createElement('button');
  key.className = kind === PAD ? 'key pad' : 'key';
  key.textContent = name;
  key.tabIndex = -1;
  key.onpointerdown = (e) => { e.preventDefault(); key.setPointerCapture(e.pointerId); press(kind, index, true); };
  key.onpointerup = key.onpointercancel = () => press(kind, index, false);
  parent.append(key);
  elements.set(`${kind}:${index}`, key);
}

for (let i = 0; i < 8; i++) addKey($('screenButtons'), BUTTON, i, `F${i + 1}`);
NAMES.forEach((name, i) => addKey($('buttons'), BUTTON, 8 + i, name));
for (let i = 0; i < 48; i++) {
  const code = PAD_ROWS[Math.floor(i / 12)][i % 12] || '';
  const label = { Minus: '-', Equal: '=', BracketLeft: '[', BracketRight: ']', Semicolon: ';',
    Quote: "'", Backslash: '\\', Comma: ',', Period: '.', Slash: '/' }[code] || code.slice(-1);
  addKey($('pads'), PAD, i, label);
}

function findKey(code) {
  if (code in KEYS) return [BUTTON, KEYS[code]];
  for (let row = 0; row < 4; row++) {
    const column = PAD_ROWS[row].indexOf(code);
    if (column >= 0) return [PAD, row * 12 + column];
  }
  return null;
}
window.addEventListener('keydown', (e) => {
  if (!$('versions').hidden) return;
  if (e.metaKey || e.ctrlKey || e.altKey) return;
  const key = findKey(e.code);
  if (!key) return;
  e.preventDefault();
  if (!e.repeat) press(...key, true);
});
window.addEventListener('keyup', (e) => {
  const key = findKey(e.code);
  if (key) press(...key, false);
});
window.addEventListener('blur', () => {
  engine.postMessage({ type: 'release' });
  for (const element of elements.values()) element.classList.remove('down');
});

let scrolled = 0;
for (const element of [$('screen'), $('knob')]) {
  element.addEventListener('wheel', (e) => {
    e.preventDefault();
    scrolled += e.deltaY / 20;
    const steps = Math.trunc(scrolled);
    if (!steps) return;
    scrolled -= steps;
    engine.postMessage({ type: 'input', kind: KNOB, index: 0, state: 0, value: Math.max(-10, Math.min(10, steps)) });
  }, { passive: false });
}

function showLights(levels) {
  levels.forEach((level, pad) => {
    const shade = level ? 60 + Math.round(level * 195 / 31) : 0;
    elements.get(`${PAD}:${pad}`).style.background = level ? `rgb(${shade},${shade},${shade})` : '';
  });
}

//-------------------------------------------------- the Tracker+ over USB
let writer = null;

async function requestTrackerPort() { // called through the main process, see ask-for-port
  try {
    return usePort(await navigator.serial.requestPort({ filters: [TRACKER] }));
  } catch {
    return false; // not plugged in, or not in Desktop Mode
  }
}

function usePort(port) {
  if (!writer) runPort(port);
  return true;
}

async function runPort(port) {
  writer = 'opening';
  try {
    await port.open({ baudRate: 115200, bufferSize: 65536 });
    writer = port.writable.getWriter();
    engine.postMessage({ type: 'opened' });
    const reader = port.readable.getReader();
    for (;;) {
      const { value, done } = await reader.read();
      if (done) break;
      engine.postMessage({ type: 'received', bytes: value });
    }
  } catch (e) {
    connection.lastProblem = String(e); // unplugged, or Desktop Mode was left
  }
  writer = null;
  engine.postMessage({ type: 'closed' });
  try { await port.close(); } catch { /* already gone */ }
}

// Outside Desktop Mode the Tracker+ has no serial port, only MIDI. Asked over MIDI, it enters Desktop
// Mode when it is not in use.
let midi = null, calling = 0; // calling: since when, 0 when no Tracker+ is there

function callTracker() {
  const outputs = midi ? [...midi.outputs.values()].filter((o) => /tracker plus/i.test(o.name)) : [];
  for (const output of outputs) {
    try { output.send(CALL); } catch { /* just unplugged */ }
  }
  calling = outputs.length ? calling || Date.now() : 0;
  showConnection();
}

async function findTracker() {
  if (!writer) {
    const ports = await navigator.serial.getPorts();
    const port = ports.find((p) => {
      const info = p.getInfo();
      return info.usbVendorId === TRACKER.usbVendorId && info.usbProductId === TRACKER.usbProductId;
    });
    if (port) usePort(port);
    else if (!await ipcRenderer.invoke('ask-for-port')) callTracker();
  } else {
    calling = 0;
  }
  setTimeout(findTracker, 1000);
}

function showConnection() {
  const c = connection;
  $('connection').textContent = c.connected ? `Tracker+ connected (firmware ${c.version})${
    firmwareMatches(c.version) === false ? '. It differs from the firmware in this app: click here' : ''}`
    : c.error === 'version' ? 'This Tracker+ firmware does not match the app: click here to update it'
      : !calling ? 'Tracker+ not connected. Plug it in by USB'
        : Date.now() - calling < 8000 ? 'Connecting to the Tracker+…'
          : 'The Tracker+ is busy or was disconnected on it. To connect, open Config > USB > Desktop Mode';
  $('connection').className = `state ${c.connected && firmwareMatches(c.version) !== false ? 'on' : 'off'}`;
  if (c.version) localStorage.setItem('trackerFirmware', c.version);
  showVersions();
}

//-------------------------------------------------- sound
let sound, soundChoice; // soundChoice: 'tracker' or 'mac', from the menu Tracker > Sound Output

async function startSound(shared) {
  sound = new AudioContext({ sampleRate: 44100, latencyHint: 'interactive' });
  await sound.audioWorklet.addModule('soundOutput.js');
  const output = new AudioWorkletNode(sound, 'sound-output', {
    numberOfInputs: 0, outputChannelCount: [2], processorOptions: { shared },
  });
  output.connect(sound.destination);
  navigator.mediaDevices.addEventListener('devicechange', chooseOutput);
  await chooseOutput();
}

const isTrackerOutput = (device) => /tracker/i.test(device.label);
const isDefault = (device) => device.deviceId === 'default'; // listed once more under its own name

// The Mac's current output. When that is the Tracker+ itself: the Mac's speakers, or else any other.
function macOutput(outputs) {
  const current = outputs.find(isDefault);
  if (!current || !isTrackerOutput(current)) return undefined;
  const others = outputs.filter((d) => !isDefault(d) && !isTrackerOutput(d));
  return others.find((d) => /built-in/i.test(d.label)) || others[0];
}

// The Tracker+ when it is chosen and there, otherwise the Mac
async function chooseOutput() {
  const devices = await navigator.mediaDevices.enumerateDevices();
  const outputs = devices.filter((d) => d.kind === 'audiooutput');
  const tracker = outputs.find((d) => isTrackerOutput(d) && !isDefault(d));
  const device = (soundChoice === 'tracker' && tracker) || macOutput(outputs);
  try {
    await sound.setSinkId(device ? device.deviceId : '');
    soundName = device ? device.label : 'this computer';
  } catch (e) {
    soundName = `none (${e.message})`;
  }
  await sound.resume();
  $('sound').textContent = `Sound: ${soundName}`;
}

//-------------------------------------------------- start
engine.onmessage = ({ data }) => {
  switch (data.type) {
    case 'send':
      if (writer && writer.write) writer.write(data.bytes).catch(() => {});
      break;
    case 'lights': showLights(data.levels); break;
    case 'stats': stats = data.stats; break;
    case 'connection': connection = { ...data.state }; showConnection(); break;
    case 'started': showConnection(); document.body.dataset.started = 'yes';
      navigator.requestMIDIAccess({ sysex: true }).then((access) => { midi = access; })
        .catch((e) => { connection.lastProblem = `MIDI: ${e}`; }).finally(findTracker);
      break;
    case 'failed': showMessage(`The Tracker could not start.\n\n${data.message}`); break;
    case 'restart': location.reload(); break;
    case 'quit': ipcRenderer.send('quit'); break;
  }
};
engine.onerror = (e) => showMessage(`The Tracker stopped.\n\n${e.message}`);

function results() {
  const s = stats;
  return [
    `App: ${versions?.app}, with firmware ${versions?.firmware}`,
    `Tracker+: ${connection.connected ? `connected, firmware ${connection.version}` : 'not connected'}`,
    `Pad to sound: ${s.audioDelayUs ? `${(s.audioDelayUs / 1000).toFixed(1)} ms` : 'not measured'}`,
    `Sound: ${soundName}, ${s.delayMs?.toFixed(1)} ms ready + ${(sound?.baseLatency * 1000).toFixed(1)} ms output, ${s.gaps} samples missing`,
    `Screen: ${s.frames} pictures, last drawing ${s.drawMs?.toFixed(1)} ms, longest list ${s.longestList}, unknown commands ${s.unknown}`,
    `Link: ${s.damaged} damaged, ${s.linkErrors} errors, ${s.resyncs} full redraws, slowest turn ${s.slowestMs?.toFixed(1)} ms`,
    connection.lastProblem ? `Last problem: ${connection.lastProblem}` : '',
  ].filter(Boolean).join('\n');
}

ipcRenderer.on('menu', (_event, what, choice) => {
  if (what === 'sound') {
    soundChoice = choice;
    if (sound) chooseOutput();
  }
  if (what === 'versions') openVersions();
  if (what === 'results') clipboard.writeText(results());
  if (what === 'restart' || what === 'quit') leave(what);
  if (what === 'controls') document.querySelector('main').classList.toggle('alone');
});

async function start() {
  const { folder, sound: choice } = await ipcRenderer.invoke('start');
  soundChoice = choice;
  const shared = createRing();
  const channel = new MessageChannel();
  const canvas = $('screen').transferControlToOffscreen();
  new Worker('screenWorker.js').postMessage({ canvas, port: channel.port1 }, [canvas, channel.port1]);
  engine.postMessage({ type: 'start', folder, shared, screen: channel.port2 }, [channel.port2]);
  await startSound(shared);
}
start().catch((e) => showMessage(String(e.stack || e)));
