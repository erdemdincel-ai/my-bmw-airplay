'use strict';
/**
 * center_test.js - the centre-screen test video (stage B): the app writes a moving test picture
 * (hud_video.js's colour bars and box, 1280 x 720, TEST_FPS) into its own renderer video file, the
 * way the receiver will write the iPhone's picture, so the path app -> renderer -> screen is checked
 * on the car before the receiver exists.
 *
 *   const ct = require('./center_test').create(log);
 *   ct.run(on)   // on: write frames; off: stop and remove the file
 *   ct.path      // the file to name with record.js setVideo
 */
const VideoFile = require('./video_file');
const Hud = require('./hud_video');

const W = 1280, H = 720, FPS = 15;
const PATH = '/dev/shm/mgu-video-mybmw_airplay-test';

function create(log) {
    let vf = null, timer = null, n = 0, base = null, atlas = null, i420 = null, err = '';
    function stop() {
        if (timer) { clearInterval(timer); timer = null; }
        if (vf) { vf.close(true); vf = null; log.info('centre test: stopped'); }
    }
    function start() {
        if (vf || err) return;
        try { vf = VideoFile.open(PATH, W, H, 3); } catch (e) { err = e.message; log.warn('centre test: ' + e.message); return; }
        base = base || Hud.stillFrame(W, H);
        atlas = atlas || Buffer.alloc(base.length);
        i420 = i420 || Buffer.alloc(base.length);
        log.info('centre test: ' + W + 'x' + H + ' at ' + FPS + ' fps in ' + PATH);
        timer = setInterval(() => {
            try { vf.write(VideoFile.atlasToI420(Hud.testFrame(base, atlas, W, H, ++n), W, H, i420)); } catch (e) { err = e.message; log.warn('centre test: ' + e.message); stop(); }
        }, 1000 / FPS);
    }
    return {
        path: PATH,
        run(on) { if (on) start(); else { stop(); err = ''; } },
        running: () => !!vf,
        error: () => err,
    };
}

module.exports = { create, PATH, W, H, FPS };
