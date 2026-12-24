/* AudioWorklet: plays PCM blocks produced by the C11 engine and delivered by the main thread. */
class PCMPlayer extends AudioWorkletProcessor {
  constructor() {
    super();
    this.queue = [];      // Float32Array chunks
    this.offset = 0;
    this.queued = 0;      // samples queued
    this.port.onmessage = (e) => {
      if (e.data && e.data.pcm) {
        this.queue.push(e.data.pcm);
        this.queued += e.data.pcm.length;
      } else if (e.data && e.data.flush) {
        this.queue = []; this.offset = 0; this.queued = 0;
      }
    };
  }
  process(inputs, outputs) {
    const out = outputs[0][0];
    for (let i = 0; i < out.length; i++) {
      if (this.queue.length === 0) { out[i] = 0; continue; }
      const chunk = this.queue[0];
      out[i] = chunk[this.offset++];
      this.queued--;
      if (this.offset >= chunk.length) { this.queue.shift(); this.offset = 0; }
    }
    const out2 = outputs[0][1];
    if (out2) out2.set(out);
    this.port.postMessage({ queued: this.queued });
    return true;
  }
}
registerProcessor("pcm-player", PCMPlayer);
