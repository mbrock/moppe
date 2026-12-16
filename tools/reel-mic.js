// The movie is outside this graph. The output is always silent, so
// monitoring levels never feeds the microphone back to the speakers.
class Mic extends AudioWorkletProcessor {
  constructor() {
    super();
    this.buffer = new Int16Array(24000);
    this.used = this.peak = this.ticks = 0;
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
      if (this.live) {
        this.buffer[this.used++] = Math.round(Math.max(-1, Math.min(1, x)) * 32767);
        if (this.used === this.buffer.length) this.flush();
      }
    }
    if (++this.ticks >= 25) {
      this.port.postMessage({ peak: this.peak });
      this.ticks = this.peak = 0;
    }
    return true;
  }
}
registerProcessor('commentary', Mic);
