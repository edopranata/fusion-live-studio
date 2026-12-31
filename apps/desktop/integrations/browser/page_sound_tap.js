// Fusion Live Studio: the AudioWorklet of a browser input's page sound (see page_sound.js).
// Runs on the browser's audio thread: gathers 1024-frame blocks of 16-bit stereo and posts
// each one that is not silent to its port (a Worker's, or the page's main thread).
class FusionTap extends AudioWorkletProcessor {
    constructor() {
        super();
        this.out = null;
        this.port.onmessage = (event) => { this.out = event.data ? event.data.port : null; };
        this.pcm = new Int16Array(2048);
        this.count = 0;
        this.loud = false;
    }
    process(inputs) {
        const channels = inputs[0];
        if (!channels || channels.length === 0) {
            return true;
        }
        const left = channels[0];
        const right = channels.length > 1 ? channels[1] : channels[0];
        for (let i = 0; i < left.length; ++i) {
            const l = Math.max(-1, Math.min(1, left[i]));
            const r = Math.max(-1, Math.min(1, right[i]));
            if (l !== 0 || r !== 0) {
                this.loud = true;
            }
            this.pcm[2 * this.count] = l * 32767;
            this.pcm[2 * this.count + 1] = r * 32767;
            if (++this.count === 1024) {
                if (this.loud) {
                    const buffer = this.pcm.buffer;
                    (this.out || this.port).postMessage(buffer, [buffer]);
                    this.pcm = new Int16Array(2048);
                }
                this.count = 0;
                this.loud = false;
            }
        }
        return true;
    }
}
registerProcessor("fusion-tap", FusionTap);
