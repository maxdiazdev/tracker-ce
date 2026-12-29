// Runs on the browser's sound thread. The layout of the shared memory is described in ring.js.
const WRITTEN = 0, READ = 1, MISSING = 2, SIGNAL = 3, HEADER = 4, FRAMES = 8192;

class SoundOutput extends AudioWorkletProcessor {
  constructor({ processorOptions: { shared } }) {
    super();
    this.state = new Int32Array(shared, 0, HEADER);
    this.samples = new Int16Array(shared, HEADER * 4);
  }

  process(_inputs, [[left, right]]) {
    const read = Atomics.load(this.state, READ);
    const ready = (Atomics.load(this.state, WRITTEN) - read) | 0;
    const count = Math.min(ready, left.length);
    for (let i = 0; i < count; i++) {
      const at = ((read + i) & (FRAMES - 1)) * 2;
      left[i] = this.samples[at] / 32768;
      right[i] = this.samples[at + 1] / 32768;
    }
    if (count < left.length) Atomics.add(this.state, MISSING, left.length - count);
    Atomics.store(this.state, READ, (read + count) | 0);
    Atomics.add(this.state, SIGNAL, 1);
    Atomics.notify(this.state, SIGNAL);
    return true;
  }
}

registerProcessor('sound-output', SoundOutput);
