'use strict';
/**
 * diag.js - the Diagnostics screen's lines: what to read out (or photograph) after a test in the car.
 *
 *   Diag.lines({ st, gpu, center, t, appVersion }) -> up to ROWS strings
 *
 * st: the receiver's status (status.js), with its detail, ports, busy ports, /dev/shm as it sees it
 * and its newest log lines; gpu: the renderer link (ctx.gpuInfo(): socket, dialect, X_READY caps,
 * on screen, the renderer's last ERROR); center: the centre test picture (center_test.js) with
 * center.snap, its file as the app and as the receiver saw it while it last ran (main.js).
 */
const fs = require('fs');

const ROWS = 30;
const MAX = 68;    // characters a row: the HMI's list cuts longer ones (about 95 seen cut in the car, with the font's widths)

/* A video file's header as this process sees it. */
function videoFile(p) {
    let st;
    try { st = fs.lstatSync(p); } catch (e) { return 'absent'; }
    if (!st.isFile()) return 'not a regular file';
    const b = Buffer.alloc(32);
    let fd = null;
    try { fd = fs.openSync(p, 'r'); fs.readSync(fd, b, 0, 32, 0); } catch (e) { return 'unreadable: ' + e.code; } finally { if (fd !== null) fs.closeSync(fd); }
    if (b.readUInt32LE(0) !== 0x4656474d) return 'no video header';
    return b.readUInt32LE(8) + 'x' + b.readUInt32LE(12) + ' seq ' + b.readUInt32LE(16) + ' uid ' + st.uid;
}

/* A long row on several, cut after a space when there is one late enough. */
function wrap(s) {
    const out = [];
    while (s.length > MAX) {
        let cut = s.lastIndexOf(' ', MAX);
        if (cut < MAX / 2) cut = MAX;
        out.push(s.slice(0, cut).trimEnd());
        s = '   ' + s.slice(cut).trimStart();
    }
    out.push(s);
    return out;
}

function lines({ st, gpu, center, live, t, appVersion }) {
    const out = [];
    const add = (s) => { wrap(String(s)).forEach((l) => out.push(l)); };
    const yes = (v) => (v ? t('yes') : t('no'));
    add(t('Receiver') + ' : ' + st.state + (st.error ? ' - ' + st.error : '') + (st.version ? ' (v' + st.version + ')' : '') + ', app v' + (appVersion || '?'));
    if (st.detail) add(t('Detail') + ' : ' + st.detail);
    if (st.state !== 'missing') {
        add(t('Wi-Fi') + ' : ' + (st.iface ? st.iface + ' ' + st.ip : t('none')) + (st.ports ? ' | ' + st.ports : '') + (st.firewall ? ' | ' + t('firewall') + ' ' + st.firewall : ''));
        add(t('Interfaces') + ' : ' + ((st.interfaces || []).join(', ') || t('none')));
        if ((st.busy || []).length) add(t('Ports in use') + ' : ' + st.busy.join(', '));
        // the car's own Wi-Fi: what the iPhone joins outside of CarPlay, and who is on it
        (st.hotspot || []).forEach((h) => add(t('Car hotspot') + ' : ' + h));
        add(t('On the Wi-Fi') + ' : ' + ((st.clients || []).join(', ') || t('nobody')));
        // the iPhone's AirPlay searches (mDNS questions) that reached the receiver, and how many it answered
        if (st.mdns) add(t('AirPlay searches (received/answered)') + ' : ' + st.mdns);
    }
    if (!gpu) add(t('Renderer') + ' : ' + t('none (software drawing)'));
    else {
        const video = gpu.caps === null ? '?' : yes(gpu.caps & 16);
        add(t('Renderer') + ' : ' + (gpu.socket || '?') + ', ' + (gpu.ready ? (gpu.native ? 'mgu-render/1' : t('old dialect')) : t('not connected')) +
            ', video ' + video + ', ' + t('on screen') + ' ' + (gpu.onScreen === null ? '?' : yes(gpu.onScreen)) +
            ', ' + t('in front') + ' ' + (gpu.front === null ? '?' : yes(gpu.front)) + (gpu.fps !== null ? ', ' + gpu.fps + ' ' + t('frames/s') : ''));
        add(t('Renderer error') + ' : ' + (gpu.lastError ? gpu.lastError + ' (x' + gpu.errors + ')' : t('none')));
        add(t('Videos named') + ' : ' + (gpu.videos.length ? gpu.videos.map((v) => v[0] + ' ' + v[1]).join(', ') : t('none')));
    }
    // the picture on the AirPlay screen (iPhone or test): the renderer as it was while it showed
    if (live) {
        const g = live.gpu || {};
        add(t('Picture shown') + ' : ' + live.file.replace('/dev/shm/', '') + ' ' + live.head + ', ' + t('on screen') + ' ' +
            (g.onScreen === null || g.onScreen === undefined ? '?' : yes(g.onScreen)) + ', ' + t('in front') + ' ' +
            (g.front === null || g.front === undefined ? '?' : yes(g.front)) + (g.fps !== null && g.fps !== undefined ? ', ' + g.fps + ' ' + t('frames/s') : '') +
            ', ' + t('Renderer error') + ' : ' + (g.lastError ? g.lastError + ' (x' + g.errors + ')' : t('none')) +
            ' (' + Math.round((Date.now() - live.at) / 1000) + ' s)');
    }
    // the centre test picture runs only on the AirPlay screen: what was seen while it last ran
    const uid = typeof process.getuid === 'function' ? process.getuid() : '?';
    const snap = center.snap;
    add(t('Test picture file') + ' : ' + (snap ? t('app') + ' ' + snap.app + ' | ' + t('receiver') + ' ' + snap.shm + ' (' + t('last run') + ')' : t('not run yet')) +
        (center.error() ? ' (' + center.error() + ')' : '') + ', app uid ' + uid);
    if (st.state !== 'missing') {
        add('/dev/shm (' + t('receiver') + ') : ' + ((st.shm || []).join(', ') || t('none')));
        const h = st.hud || {};
        add(t('HUD') + ' : ' + (h.state || '?') + (h.size ? ' ' + h.size : '') + (h.fps ? ', ' + h.fps + ' ' + t('frames/s') : '') + (h.error ? ' (' + h.error + ')' : ''));
        const c = st.cluster || {};
        add(t('Cluster') + ' : ' + (c.state || '?') + (c.size ? ' ' + c.size : '') + (c.fps ? ', ' + c.fps + ' ' + t('frames/s') : '') + (c.error ? ' (' + c.error + ')' : ''));
        // what the head unit has for sound (AirPlay audio is the next step)
        add(t('Sound') + ' : ' + ((st.audio || []).join(', ') || '?'));
        add(t('Receiver log') + ' :');
        const room = ROWS - out.length;
        const tail = [];
        for (let i = (st.log || []).length - 1; i >= 0 && tail.length < room; i--) {
            const parts = wrap(String(st.log[i]));
            tail.unshift(...parts.slice(0, room - tail.length));
        }
        tail.forEach((l) => out.push(l));
    }
    return out.slice(0, ROWS);
}

module.exports = { lines, videoFile, ROWS };
