// Fusion Live Studio: the sound of a browser input for the mixer.
//
// Runs in every frame of the page (also cross-origin frames such as a YouTube player),
// before the page's own scripts. Sound of <audio> and <video> elements and of the page's own
// Web Audio is led into one capture graph per frame; nothing reaches the speakers (the
// page is muted, and the graph ends in silence). Each block of sound (16-bit stereo at
// 48 kHz) goes as a binary message over a WebSocket to Fusion's page sound server on the
// loopback address (PageSoundServer, its own thread); until that is open, or when the site
// does not allow it (Content Security Policy), as a console message:
// "\u0001fusion-sound:<frame>:<base64>", which Fusion handles on its UI thread. Silent
// blocks are not sent. The console function and WebSocket are taken before the page can
// replace them. Fusion writes the server's address in place of __FUSION_SOUND_SOCKET__.
//
// Where the site allows it, the blocks are made by an AudioWorklet on the browser's audio
// thread and go through a MessagePort to a Worker that owns the socket: the page's main
// thread, busy with a video site's own scripts, has no part in it (with a ScriptProcessor on
// that thread the sound still broke every few seconds, 2027-01-01). Without a Worker the
// worklet's blocks go through the main thread; without a worklet a ScriptProcessor makes
// them there. The way taken is reported once: "\u0001fusion-sound-status:<way>".
(() => {
    "use strict";
    if (window.__fusionPageSound || typeof AudioContext !== "function") {
        return;
    }
    Object.defineProperty(window, "__fusionPageSound", { value: true });

    const send = console.debug.bind(console);
    const Socket = typeof WebSocket === "function" ? WebSocket : null;
    const socketUrl = "__FUSION_SOUND_SOCKET__";
    const frameId = Math.random().toString(36).slice(2);
    const tag = "\u0001fusion-sound:" + frameId + ":";
    const Context = AudioContext;
    const connect = AudioNode.prototype.connect;
    const disconnect = AudioNode.prototype.disconnect;
    const play = HTMLMediaElement.prototype.play;
    const kRate = 48000;
    const kBlock = 1024;

    let context = null;
    let input = null;

    // Worklet and Worker code, loaded from blob addresses (through a Trusted Types policy
    // where the site enforces them).
    // The worklet's code (page_sound_tap.js): Fusion serves it at fusion-sound://page/tap.js, a
    // scheme that no Content Security Policy applies to (a video site's policies allow no
    // blob: scripts), and writes it here for a blob address where that scheme is missing.
    const kTapCode = __FUSION_SOUND_TAP__;
    const kSenderCode = `
let socket = null;
let open = false;
let url = "";
let frame = "";
let told = false;
function refused() {
    if (!told) {
        told = true;
        postMessage("refused");
    }
}
function connect() {
    let opened = false;
    try {
        socket = new WebSocket(url);
    } catch (e) {
        socket = null;
        refused();
        return;
    }
    // A connection the site's policy blocks in a Worker neither opens nor closes.
    setTimeout(() => { if (!opened) refused(); }, 3000);
    socket.binaryType = "arraybuffer";
    socket.onopen = () => { opened = true; open = true; socket.send(frame); postMessage("socket"); };
    socket.onclose = () => {
        open = false;
        socket = null;
        if (opened) {
            setTimeout(connect, 5000);
        } else {
            refused();
        }
    };
    socket.onerror = () => {};
}
onmessage = (event) => {
    url = event.data.url;
    frame = event.data.frame;
    if (url.startsWith("ws://")) {
        connect();
    }
    event.data.port.onmessage = (message) => {
        const buffer = message.data;
        if (open && socket.bufferedAmount < ${4 * 48000}) {
            socket.send(buffer);
        } else {
            postMessage(buffer, [buffer]);
        }
    };
};
`;
    let policy = null;
    function trusted(url) {
        if (window.trustedTypes && typeof window.trustedTypes.createPolicy === "function") {
            try {
                policy = policy || window.trustedTypes.createPolicy("fusion-page-sound", { createScriptURL: (u) => u });
                return policy.createScriptURL(url);
            } catch (e) {
                // No policy allowed: the plain address may still be accepted.
            }
        }
        return url;
    }
    function scriptUrl(code) {
        return trusted(URL.createObjectURL(new Blob([code], { type: "text/javascript" })));
    }

    let reported = "";
    function report(way) {
        if (way !== reported) {
            reported = way;
            send("\u0001fusion-sound-status:" + way);
        }
    }

    // The socket to Fusion. Opened again 5 s after it closed, but not after a first try that
    // never opened: the site refused it, and every try would be reported to the site.
    let socket = null;
    let socketOpen = false;
    function openSocket() {
        if (!Socket || !socketUrl.startsWith("ws://")) {
            return;
        }
        let opened = false;
        try {
            socket = new Socket(socketUrl);
        } catch (e) {
            socket = null;
            return;
        }
        socket.binaryType = "arraybuffer";
        // The frame's name first: its sound stays one stream whichever way a block goes.
        socket.onopen = () => { opened = true; socketOpen = true; socket.send(frameId); };
        socket.onclose = () => {
            socketOpen = false;
            socket = null;
            if (opened) {
                setTimeout(openSocket, 5000);
            }
        };
        socket.onerror = () => {};
    }

    // Interleaved 16-bit stereo of a block, or null when it is silent.
    function pcmOf(left, right) {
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
        return loud ? pcm : null;
    }

    function base64(pcm) {
        const bytes = new Uint8Array(pcm.buffer);
        let text = "";
        for (let i = 0; i < bytes.length; i += 4096) {
            text += String.fromCharCode.apply(null, bytes.subarray(i, i + 4096));
        }
        return btoa(text);
    }

    // A block made on the main thread (ScriptProcessor, or a worklet without a Worker).
    function sendBlock(pcm) {
        // A socket that does not keep up (over 1 s of sound waiting) is left for the console.
        if (socketOpen && socket.bufferedAmount < kRate * 4) {
            socket.send(pcm.buffer);
        } else {
            send(tag + base64(pcm));
        }
    }

    let workletRefusal = "not available";
    let schemeRefusal = "";
    // The worklet in place of the ScriptProcessor, once it is loaded; false where the site
    // does not allow it.
    async function useWorklet(processor, silence) {
        if (!context.audioWorklet || typeof AudioWorkletNode !== "function") {
            return false;
        }
        let tap;
        try {
            try {
                await context.audioWorklet.addModule(trusted("fusion-sound://page/tap.js"));
            } catch (e) {
                schemeRefusal = String(e && e.name ? e.name : e);
                await context.audioWorklet.addModule(scriptUrl(kTapCode));
            }
            tap = new AudioWorkletNode(context, "fusion-tap", {
                numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [2],
                channelCount: 2, channelCountMode: "explicit", channelInterpretation: "speakers" });
        } catch (e) {
            workletRefusal = String(e && e.name ? e.name : e) + (schemeRefusal ? ", fusion-sound: " + schemeRefusal : "");
            return false;
        }
        let worker = null;
        let workerRefusal = "";
        try {
            worker = new Worker(scriptUrl(kSenderCode));
        } catch (e) {
            worker = null;
            workerRefusal = String(e && e.name ? e.name : e);
        }
        const mainThread = (way) => {
            tap.port.onmessage = (event) => sendBlock(new Int16Array(event.data));
            tap.port.postMessage({ port: null });
            openSocket();
            report(way);
        };
        if (worker) {
            const channel = new MessageChannel();
            worker.onmessage = (event) => {
                if (event.data === "socket") {
                    report("worklet and worker");
                } else if (event.data === "refused") {
                    report("worklet and worker, console messages (socket refused)");
                } else {
                    send(tag + base64(new Int16Array(event.data)));
                }
            };
            worker.onerror = () => mainThread("worklet, main thread (worker refused)");
            worker.postMessage({ url: socketUrl, frame: frameId, port: channel.port2 }, [channel.port2]);
            tap.port.postMessage({ port: channel.port1 }, [channel.port1]);
        } else {
            mainThread("worklet, main thread (worker refused: " + workerRefusal + ")");
        }
        connect.call(input, tap);
        connect.call(tap, silence);
        disconnect.call(input, processor);
        processor.onaudioprocess = null;
        return true;
    }

    // The capture graph of this frame: input ─ processor (sends) ─ silence ─ destination;
    // the worklet takes the processor's place when it is ready.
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
            const pcm = pcmOf(event.inputBuffer.getChannelData(0), event.inputBuffer.getChannelData(1));
            if (pcm) {
                sendBlock(pcm);
            }
        };
        openSocket();
        connect.call(input, processor);
        connect.call(processor, silence);
        connect.call(silence, context.destination);
        useWorklet(processor, silence).then((used) => {
            if (!used) {
                report("script processor on the main thread (worklet refused: " + workletRefusal + ")");
            }
        });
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
