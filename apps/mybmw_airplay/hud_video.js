'use strict';
/**
 * hud_video.js - a video layer on the head-up display, through cluster-render (idrive-apps
 * native/cluster-render, its Node client cluster_render_client.js, MPL-2.0, copied here).
 *
 *   const hud = require('./hud_video').create(ctx.log);
 *   hud.update(allowed, source)   // every tick: allowed = drive_gate says so; source 'test' | null
 *   hud.info()                    // { state, size, fps, error } for the status lines
 *
 * The layer exists only while allowed is true and a source is set: the moment either goes, the
 * layer is dropped (gone from the HUD in the service's next flush, no fade). Until stage C the only
 * source is 'test': a moving test picture (colour bars and a box going round) as 4:2:0 frames at
 * TEST_FPS, the same path the receiver's picture will take, to check on the car that the HUD shows
 * video when stopped, and at what frame rate. Stage C's receiver feeds the real picture
 * from the native side (native/airplayd/README.md).
 */
const { ClusterRender } = require('./cluster_render_client');

const TEST_FPS = 15;

function parseSize(targets, name) {
    const m = new RegExp('(?:^|,)' + name + ':(\\d+)x(\\d+)').exec(targets || '');
    return m ? { w: Number(m[1]) & ~3, h: Number(m[2]) & ~1 } : null;
}

/* the test picture's still part: 8 colour bars (Y, U, V per bar, BT.601 limited range) */
const BARS = [[180, 128, 128], [168, 44, 136], [145, 147, 44], [133, 63, 52], [63, 193, 204], [51, 109, 212], [28, 212, 120], [16, 128, 128]];

function stillFrame(w, h) {
    const buf = Buffer.alloc(w * h * 3 / 2);
    const uOff = w * h, cw = w >> 1, ch = h >> 1;
    for (let y = 0; y < h; y++) {
        for (let b = 0; b < 8; b++) {
            const x0 = Math.floor(b * w / 8), x1 = Math.floor((b + 1) * w / 8);
            buf.fill(BARS[b][0], y * w + x0, y * w + x1);
        }
    }
    // U and V side by side (cw each) in ch rows (cluster-render PROTOCOL.md, Frames)
    for (let y = 0; y < ch; y++) {
        for (let b = 0; b < 8; b++) {
            const x0 = Math.floor(b * cw / 8), x1 = Math.floor((b + 1) * cw / 8);
            buf.fill(BARS[b][1], uOff + y * w + x0, uOff + y * w + x1);
            buf.fill(BARS[b][2], uOff + y * w + cw + x0, uOff + y * w + cw + x1);
        }
    }
    return buf;
}

/* a white box going round the picture over the bars: motion, so a dropped frame shows */
function testFrame(base, out, w, h, n) {
    base.copy(out);
    const s = Math.round(h / 4) & ~1, t = (n % (TEST_FPS * 4)) / (TEST_FPS * 4);
    const cx = Math.round((w - s) / 2 + Math.cos(t * 2 * Math.PI) * (w - s) / 2.4) & ~1;
    const cy = Math.round((h - s) / 2 + Math.sin(t * 2 * Math.PI) * (h - s) / 2.4) & ~1;
    for (let y = cy; y < cy + s; y++) out.fill(235, y * w + cx, y * w + cx + s);
    const uOff = w * h, cw = w >> 1;
    for (let y = cy >> 1; y < (cy + s) >> 1; y++) {
        out.fill(128, uOff + y * w + (cx >> 1), uOff + y * w + ((cx + s) >> 1));
        out.fill(128, uOff + y * w + cw + (cx >> 1), uOff + y * w + cw + ((cx + s) >> 1));
    }
    return out;
}

function create(log, app, target) {
    target = target || 'hud';
    const tag = target === 'hud' ? 'hud' : 'cluster';
    let cr = null, ref = null, timer = null, size = null, base = null, out = null, n = 0;
    let state = 'off', error = '', sent = 0, sentAt = Date.now(), fps = 0;

    function connect() {
        if (cr) return;
        cr = new ClusterRender(app || 'mybmw_airplay');
        cr.on('ready', () => {
            size = parseSize(cr.targets, target);
            log.info(tag + ': cluster-render ready, targets ' + cr.targets);
            if (!size) { state = 'unavailable'; error = target === 'hud' ? 'no head-up display' : 'no such cluster target'; drop(); }
        });
        cr.on('layer', (r, st, reason) => {
            if (r !== ref) return;
            state = st === 'shown' ? 'on' : st;
            error = reason || '';
            log.info(tag + ': layer ' + st + (reason ? ' (' + reason + ')' : ''));
        });
        cr.on('quarantine', (reason) => { if (reason) { state = 'unavailable'; error = reason; log.warn(tag + ': quarantine ' + reason); } });
        cr.on('error', (e) => { error = String(e && e.message || e); });
        cr.connect();
    }

    function drop() {
        if (timer) { clearInterval(timer); timer = null; }
        if (cr && ref !== null) { cr.drop(ref); log.info(tag + ': layer dropped'); }
        ref = null;
        if (state !== 'unavailable') state = 'off';
    }

    function start() {
        if (ref !== null || !cr || !cr.ready || !size) return;
        ref = cr.video({ target, klass: 'content', x: 0, y: 0, w: size.w, h: size.h, vw: size.w, vh: size.h });
        base = stillFrame(size.w, size.h);
        out = Buffer.alloc(base.length);
        state = 'starting'; n = 0;
        log.info(tag + ': test picture ' + size.w + 'x' + size.h + ' at ' + TEST_FPS + ' fps');
        timer = setInterval(() => {
            if (cr.frame(ref, testFrame(base, out, size.w, size.h, ++n), n)) sent++;
            const now = Date.now();
            if (now - sentAt >= 2000) { fps = Math.round(sent * 10000 / (now - sentAt)) / 10; sent = 0; sentAt = now; }
        }, 1000 / TEST_FPS);
    }

    return {
        update(allowed, source) {
            if (!allowed || !source) { drop(); return; }
            connect();
            if (!cr.ready) { state = 'waiting'; error = 'cluster-render not running'; return; }
            if (!size) return;
            start();
        },
        info: () => ({ state, error, fps, size: size ? size.w + 'x' + size.h : '' }),
        close() { drop(); if (cr) cr.close(); cr = null; },
    };
}

module.exports = { create, parseSize, stillFrame, testFrame, TEST_FPS };
