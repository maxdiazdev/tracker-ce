// Draws the window's screen from the same commands as the Tracker+ gets
const path = require('path');
const here = path.dirname(decodeURIComponent(new URL(self.location.href).pathname));
const WIDTH = 800, HEIGHT = 480;

self.onmessage = async ({ data: { canvas, port } }) => {
  const context = canvas.getContext('2d', { alpha: false });
  const waiting = [];
  port.onmessage = ({ data }) => waiting.push(data);

  const m = await require(path.join(here, 'engine/screen.js'))();
  const run = (words) => {
    m.HEAPU32.set(words, m._sc_buffer() >> 2);
    const p = m._sc_run(words.length);
    if (p) {
      const pixels = new Uint8ClampedArray(m.HEAPU8.buffer, p, WIDTH * HEIGHT * 4);
      context.putImageData(new ImageData(new Uint8ClampedArray(pixels), WIDTH, HEIGHT), 0, 0);
    }
  };
  waiting.forEach(run);
  port.onmessage = ({ data }) => run(data);
};
