// The main thread follows the energy of short blocks, never their words.
// Times are measured on the microphone clock. A busy video decoder can't
// turn an isolated click into a long comment.
export class VoicePace {
  constructor() {
    this.reset();
  }
  reset(override = false) {
    this.override = override;
    this.held = this.above = false;
    this.voice = this.gap = this.depth = 0;
  }
  update(db, dt, threshold = -40, hold = 2.2, release = 1.15) {
    // Let quiet syllables through after a loud one. Ignore a tap or cough,
    // join syllables, and wait through a breath before rolling again.
    this.above = db >= threshold - (this.above ? 4 : 0);
    this.gap = this.above ? 0 : this.gap + dt;
    if (this.override) {
      if (this.gap >= release) this.reset();
      return 1;
    }
    if (this.held) {
      if (this.gap < release) return 0;
      this.held = false;
      this.voice = 0;
    }
    if (this.above) {
      this.voice += dt;
    } else if (this.gap > .32 || this.voice < .12) {
      this.voice = Math.max(0, this.voice - 2 * dt);
    }
    const active = this.voice >= .12 && this.gap <= .32;
    this.depth = Math.max(0, Math.min(1, this.depth +
      (active ? dt / (hold - .12) : -dt / .8)));
    if (this.depth === 1 && this.above) {
      this.held = true;
      return 0;
    }
    const x = this.depth;
    return 1 - .7 * x * x * (3 - 2 * x);
  }
}

// The movie is outside this graph. The output is always silent, so
// monitoring levels never feeds the microphone back to the speakers.
if (globalThis.registerProcessor) registerProcessor('commentary',
class Mic extends AudioWorkletProcessor {
  constructor() {
    super();
    this.buffer = new Int16Array(24000);
    this.used = this.peak = this.samples = this.energy = 0;
    this.live = false;
    this.port.onmessage = ({ data }) => {
      if (data === 'start') {
        this.live = true;
        this.port.postMessage({ origin: currentFrame });
      }
      if (data === 'stop') {
        this.live = false;
        this.flush();
        this.port.postMessage({ stopped: true });
      }
    };
  }
  flush() {
    if (!this.used) return;
    const pcm = this.buffer.slice(0, this.used);
    this.port.postMessage({ pcm }, [pcm.buffer]);
    this.used = 0;
  }
  process(inputs) {
    const input = inputs[0][0];
    if (!input) return true;
    for (const x of input) {
      this.peak = Math.max(this.peak, Math.abs(x));
      this.energy += x * x;
      if (this.live) {
        this.buffer[this.used++] = Math.round(Math.max(-1, Math.min(1, x)) * 32767);
        if (this.used === this.buffer.length) this.flush();
      }
    }
    this.samples += input.length;
    if (this.samples >= 2048) {
      const db = 10 * Math.log10(Math.max(1e-10, this.energy / this.samples));
      this.port.postMessage({ peak: this.peak, db, dt: this.samples / sampleRate });
      this.samples = this.peak = this.energy = 0;
    }
    return true;
  }
});
