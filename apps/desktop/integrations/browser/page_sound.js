// Fusion Live Studio: the sound of a browser input for the mixer.
//
// Runs in every frame of the page (also cross-origin frames such as a YouTube player),
// before the page's own scripts. Sound of <audio> and <video> elements and of the page's own
// Web Audio is led into one capture graph per frame; nothing reaches the speakers (the
// page is muted, and the graph ends in silence). Each block of sound is sent as a console
// message: "\u0001fusion-sound:<frame>:<base64 of 16-bit stereo at 48 kHz>". Silent blocks
// are not sent. The console function is taken before the page can replace it.
(() => {
    "use strict";
    if (window.__fusionPageSound || typeof AudioContext !== "function") {
        return;
    }
    Object.defineProperty(window, "__fusionPageSound", { value: true });

    const send = console.debug.bind(console);
    const tag = "\u0001fusion-sound:" + Math.random().toString(36).slice(2) + ":";
    const Context = AudioContext;
    const connect = AudioNode.prototype.connect;
    const play = HTMLMediaElement.prototype.play;
    const kRate = 48000;
    const kBlock = 1024;

    let context = null;
    let input = null;

    function encode(left, right) {
        const pcm = new Int16Array(left.length * 2);
        let loud = false;
        for (let i = 0; i < left.length; ++i) {
            const l = Math.max(-1, Math.min(1, left[i]));
            const r = Math.max(-1, Math.min(1, right[i]));
            if (l !== 0 || r !== 0) {
                loud = true;
            }
            pcm[2 * i] = l * 32767;
            pcm[2 * i + 1] = r * 32767;
        }
        if (!loud) {
            return null;
        }
        const bytes = new Uint8Array(pcm.buffer);
        let text = "";
        for (let i = 0; i < bytes.length; i += 4096) {
            text += String.fromCharCode.apply(null, bytes.subarray(i, i + 4096));
        }
        return btoa(text);
    }

    // The capture graph of this frame: input ─ processor (sends) ─ silence ─ destination.
    function capture() {
        if (context) {
            return context;
        }
        context = new Context({ sampleRate: kRate, latencyHint: "interactive" });
        input = context.createGain();
        const processor = context.createScriptProcessor(kBlock, 2, 2);
        const silence = context.createGain();
        silence.gain.value = 0;
        processor.onaudioprocess = (event) => {
            const data = encode(event.inputBuffer.getChannelData(0), event.inputBuffer.getChannelData(1));
            if (data) {
                send(tag + data);
            }
        };
        connect.call(input, processor);
        connect.call(processor, silence);
        connect.call(silence, context.destination);
        const resume = () => { if (context.state !== "running") context.resume().catch(() => {}); };
        resume();
        document.addEventListener("play", resume, true);
        return context;
    }

    const elements = new WeakSet();
    function captureElement(element) {
        if (!(element instanceof HTMLMediaElement) || elements.has(element)) {
            return;
        }
        elements.add(element);
        try {
            connect.call(capture().createMediaElementSource(element), input);
        } catch (e) {
            // Already led into a graph of the page: that graph is captured below.
        }
    }

    HTMLMediaElement.prototype.play = function () {
        captureElement(this);
        return play.apply(this, arguments);
    };
    document.addEventListener("play", (event) => captureElement(event.target), true);

    // The page's own Web Audio: whatever it leads to its speakers also comes to the capture
    // graph, through a media stream (graphs of two contexts cannot be joined directly).
    const bridges = new WeakMap();
    AudioNode.prototype.connect = function (target) {
        const result = connect.apply(this, arguments);
        try {
            if (target instanceof AudioDestinationNode && target.context !== context &&
                typeof target.context.createMediaStreamDestination === "function") {
                let bridge = bridges.get(target.context);
                if (!bridge) {
                    bridge = target.context.createMediaStreamDestination();
                    bridges.set(target.context, bridge);
                    connect.call(capture().createMediaStreamSource(bridge.stream), input);
                }
                connect.call(this, bridge);
            }
        } catch (e) {
            // The page's sound goes on as it would without capture.
        }
        return result;
    };
})();
