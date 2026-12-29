// Messages between the Mac and the Tracker+ in Desktop Mode.
// The format is described in core/interface/desktopMode/desktopLink.h.
const PROTOCOL_VERSION = 1;
const MAX_DRAW_WORDS = 4088 / 4;

const FROM_TRACKER = { HELLO: 0x01, INPUT: 0x02, PONG: 0x03, AUDIO_DELAY: 0x04, DRAW_DONE: 0x05 };
const TO_TRACKER = { HELLO: 0x81, PING: 0x82, LIGHTS: 0x83, DRAW: 0x84 };

// Asks a Tracker+ outside Desktop Mode to enter it: a MIDI message, see desktopCall.h
const CALL = [0xf0, 0x7d, ...Buffer.from('T+DESK'), 0xf7];

const MAX_PAYLOAD = 4092;

function buildFrame(type, payload = []) {
  const n = payload.length;
  const out = new Uint8Array(n + 6);
  out.set([0xa5, 0x5a, type, n & 255, n >> 8]);
  out.set(payload, 5);
  let sum = 0;
  for (let i = 2; i < n + 5; i++) sum += out[i];
  out[n + 5] = sum;
  return out;
}

class Parser {
  constructor(onMessage) {
    this.onMessage = onMessage;
    this.buffer = new Uint8Array(0);
    this.errors = 0;
  }

  push(bytes) {
    const b = new Uint8Array(this.buffer.length + bytes.length);
    b.set(this.buffer);
    b.set(bytes, this.buffer.length);
    let i = 0;
    while (b.length - i >= 6) {
      if (b[i] !== 0xa5 || b[i + 1] !== 0x5a) { i++; continue; }
      const n = b[i + 3] | (b[i + 4] << 8);
      if (n > MAX_PAYLOAD) { this.errors++; i += 2; continue; }
      if (b.length - i < n + 6) break;
      let sum = 0;
      for (let k = i + 2; k < i + 5 + n; k++) sum += b[k];
      if ((sum & 255) !== b[i + 5 + n]) { this.errors++; i += 2; continue; }
      this.onMessage(b[i + 2], b.subarray(i + 5, i + 5 + n));
      i += n + 6;
    }
    this.buffer = b.slice(i);
  }
}

module.exports = { PROTOCOL_VERSION, MAX_DRAW_WORDS, FROM_TRACKER, TO_TRACKER, CALL, buildFrame, Parser };
