// The sound on its way from the engine to the output, in memory shared by both threads.
// Whole numbers: frames written, frames read, frames missing, reader's wake-up signal.
const WRITTEN = 0, READ = 1, MISSING = 2, SIGNAL = 3, HEADER = 4;
const FRAMES = 8192; // a power of two

function createRing() {
  return new SharedArrayBuffer(HEADER * 4 + FRAMES * 4);
}

function openRing(shared) {
  return {
    state: new Int32Array(shared, 0, HEADER),
    samples: new Int16Array(shared, HEADER * 4),
  };
}

module.exports = { WRITTEN, READ, MISSING, SIGNAL, HEADER, FRAMES, createRing, openRing };
