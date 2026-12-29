// The Tracker's own thread. It wakes up each time the sound output has used a block (every 2.9 ms),
// refills the sound, handles input that came in and runs the Tracker's main loop for a moment.
const path = require('path');
const here = path.dirname(decodeURIComponent(new URL(self.location.href).pathname));
const { Engine, BLOCK } = require(path.join(here, 'engine.js'));
const { WRITTEN, READ, MISSING, SIGNAL, FRAMES, openRing } = require(path.join(here, 'ring.js'));

const MIN_FILL = 2 * BLOCK, MAX_FILL = 16 * BLOCK;
const CALM_MS = 20000; // without a gap for this long, try with less delay again

let engine, ring, fill = MIN_FILL, missing = 0, lastChange = 0, lastRead = 0, lastReadAt = 0;
let blocks = 0, slowest = 0, timer, running = true, gapsAtStart = 0;

function refillSound() {
  const { state, samples } = ring;
  const now = performance.now();
  let read = Atomics.load(state, READ);

  if (read !== lastRead) {
    lastRead = read;
    lastReadAt = now;
  } else if (now - lastReadAt > 100) {
    // no sound output at the moment: the Tracker's clock still has to run
    const due = Math.floor((now - lastReadAt - 100) * 44.1);
    read = Math.min(read + due, Atomics.load(state, WRITTEN)) | 0;
    Atomics.store(state, READ, read);
    lastRead = read;
    if (due > 0) lastReadAt = now - 100;
  }

  const gaps = Atomics.load(state, MISSING);
  if (gaps !== missing) {
    missing = gaps;
    if (now - lastChange > 30) {
      fill = Math.min(fill + BLOCK, MAX_FILL);
      lastChange = now;
    }
  } else if (now - lastChange > CALM_MS && fill > MIN_FILL) {
    fill -= BLOCK;
    lastChange = now;
  }

  let written = Atomics.load(state, WRITTEN);
  while (((written - read) | 0) < fill) {
    const block = engine.audio();
    const at = (written & (FRAMES - 1)) * 2;
    samples.set(block, at); // blocks never cross the end: the size is a multiple of a block
    written = (written + BLOCK) | 0;
    Atomics.store(state, WRITTEN, written);
    blocks++;
  }
}

function tick() {
  if (!running) return;
  const start = performance.now();
  refillSound();
  const state = engine.update();
  slowest = Math.max(slowest, performance.now() - start);
  if (state) {
    running = false;
    postMessage({ type: state === 1 ? 'quit' : 'restart' });
  }
}

function loop() {
  if (!running) return;
  const signal = Atomics.load(ring.state, SIGNAL);
  tick();
  const wait = Atomics.waitAsync(ring.state, SIGNAL, signal, 4);
  if (wait.async) wait.value.then(loop);
  else setTimeout(loop, 0);
}

function report() {
  postMessage({
    type: 'stats',
    stats: {
      ...engine.stats, connected: engine.connected, delayMs: fill / 44.1, gaps: missing - gapsAtStart, blocks,
      slowestMs: slowest, frames: engine.t._td_stat(0), unknown: engine.t._td_stat(1),
      longestList: engine.t._td_stat(2), linkErrors: engine.parser.errors,
    },
  });
  slowest = 0;
}

async function start({ folder, shared, screen }) {
  ring = openRing(shared);
  const tracker = await require(path.join(here, 'engine/tracker.js'))();
  engine = new Engine(tracker, folder, {
    screen: (words) => screen.postMessage(words, [words.buffer]),
    lights: (levels) => postMessage({ type: 'lights', levels }),
    send: (bytes) => postMessage({ type: 'send', bytes }, [bytes.buffer]),
    connection: (state) => postMessage({ type: 'connection', state }),
  });
  timer = setInterval(report, 1000);
  setTimeout(() => { gapsAtStart = missing; }, 2000); // the output was waiting for the Tracker
  postMessage({ type: 'started' });
  loop();
}

self.onmessage = ({ data }) => {
  if (data.type === 'start') {
    start(data).catch((e) => postMessage({ type: 'failed', message: String(e && e.stack || e) }));
    return;
  }
  if (!engine) {
    if (data.type === 'leave') postMessage({ type: data.then });
    return;
  }
  switch (data.type) {
    case 'leave':
      running = false;
      engine.saveWork();
      postMessage({ type: data.then });
      break;
    case 'input': engine.input(data.kind, data.index, data.state, data.value || 0); break;
    case 'release': engine.releaseAll(); break;
    case 'received': engine.receive(data.bytes); break;
    case 'opened': engine.portOpened(); break;
    case 'closed': engine.portClosed(); break;
  }
};

self.onerror = (event) => { running = false; clearInterval(timer); return !event; };
