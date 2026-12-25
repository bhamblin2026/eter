// Éter remote microphone: audio thread. Input: the microphone, resampled to 48 kHz mono and handed over in 20 ms blocks.
// Output: the program sent back by Éter (48 kHz mono), with a small jitter buffer.
'use strict';

class EterMic extends AudioWorkletProcessor {
  constructor() {
    super();
    this.step = sampleRate / 48000;            // input samples per 48 kHz sample
    this.pos = 0; this.prev = 0;
    this.block = new Int16Array(960); this.n = 0; this.peak = 0;
    this.ring = new Float32Array(48000 * 2); this.w = 0; this.r = 0; this.frac = 0; this.primed = false; this.env = 0; this.last = 0;
    this.target = 5760;                        // 120 ms
    this.port.onmessage = (e) => {
      if (e.data === 'clear') { this.r = this.w; this.primed = false; return; }
      const x = new Int16Array(e.data);
      if (this.w - this.r + x.length > this.ring.length) this.r = this.w;
      for (let i = 0; i < x.length; i++) this.ring[(this.w + i) % this.ring.length] = x[i] / 32768;
      this.w += x.length;
    };
  }

  process(inputs, outputs) {
    const inp = inputs[0];
    const n = outputs[0][0].length;
    const ch = inp.length;
    // Microphone: linear interpolation between neighbouring samples; a missing input (just switched) counts as silence.
    let p = this.pos;                          // position in the block; −1 … 0 lies between the previous block's last sample and the first
    const at = (i) => { if (i < 0) return this.prev; let v = 0; for (let c = 0; c < ch; c++) v += inp[c][i]; return ch ? v / ch : 0; };
    while (p <= n - 1) {
      const k = Math.floor(p), t = p - k;
      const v = t === 0 ? at(k) : at(k) * (1 - t) + at(k + 1) * t;
      const a = Math.abs(v);
      if (a > this.peak) this.peak = a;
      this.block[this.n++] = Math.max(-32768, Math.min(32767, Math.round(v * 32767)));
      if (this.n === 960) {
        const b = this.block;
        this.block = new Int16Array(960);
        this.n = 0;
        this.port.postMessage({ pcm: b.buffer, peak: this.peak, t: currentTime }, [b.buffer]);
        this.peak = 0;
      }
      p += this.step;
    }
    this.prev = at(n - 1);
    this.pos = p - n;
    // The program in the headphones.
    const out = outputs[0];
    const L = this.ring.length;
    if (!this.primed && this.w - this.r >= this.target) this.primed = true;
    if (this.primed && this.w - this.r > this.target * 3) { this.r = this.w - this.target; this.env = 0; }
    const rate = (48000 / sampleRate) * (1 + Math.max(-1, Math.min(1, (this.w - this.r - this.target) / this.target)) * 0.004);
    for (let i = 0; i < n; i++) {
      let v = 0;
      if (this.primed && this.r + 1 < this.w) {
        const a = this.ring[this.r % L], b = this.ring[(this.r + 1) % L];
        v = a + (b - a) * this.frac;
        this.last = v;
        this.env = Math.min(1, this.env + 0.004);
        this.frac += rate;
        const s = Math.floor(this.frac);
        this.r += s; this.frac -= s;
      } else {
        this.primed = false;
        this.env = Math.max(0, this.env - 0.004);
        v = this.last;
      }
      for (let c = 0; c < out.length; c++) out[c][i] = v * this.env;
    }
    return true;
  }
}
registerProcessor('eter-mic', EterMic);
