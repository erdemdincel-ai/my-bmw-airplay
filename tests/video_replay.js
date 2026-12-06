'use strict';
// node tests/video_replay.js OUT_DIR - stage B check with the real renderer, off the car: writes one test
// frame to /dev/shm/mgu-video-mybmw_airplay-test (video_file.js) and the stream the app's GPU path sends
// for it (kit renderd.js, native dialect: VIDEO message + op 19) to OUT_DIR/stream.bin. Then replay it
// in mgu-render (idrive7-apps kit/renderd, its docker/test image), /dev/shm shared:
//   docker run --rm -v <idrive7-apps>/kit/renderd/build/host:/b -v OUT_DIR:/o -v /dev/shm:/dev/shm \
//       mgu-render-test /b/mgu-render --replay /o/stream.bin --out /o/frame.pam
// frame.pam shows the colour bars fitted into the 1920 x 720 screen.
const path = require('path');
const fs = require('fs');
const root = path.join(__dirname, '..');
const rec = require(path.join(root, 'kit/runtime/record'));
const { RenderClient } = require(path.join(root, 'kit/runtime/renderd'));
const V = require(path.join(root, 'apps/mybmw_airplay/video_file'));
const H = require(path.join(root, 'apps/mybmw_airplay/hud_video'));
const out = process.argv[2] || 'preview';
fs.mkdirSync(out, { recursive: true });
const w = 1280, h = 720;
const vf = V.open('/dev/shm/mgu-video-mybmw_airplay-test', w, h, 3);
const base = H.stillFrame(w, h), atlas = Buffer.alloc(base.length), i420 = Buffer.alloc(base.length);
vf.write(V.atlasToI420(H.testFrame(base, atlas, w, h, 10), w, h, i420));
const c = new RenderClient('mybmw_airplay', { info() {}, warn: console.warn }, { file: path.join(out, 'stream.bin'), native: true });
c.connect();
setImmediate(() => {
    c.place({ x: 0, y: 0, w: 1920, h: 720, scale: 1.2, ox: 0, oy: 0 });
    c.show(true);
    rec.setVideo(1, vf.path);
    c.frame(new rec.Recorder(1600, 600).clear('#101010').video(1, 0, 0, 1600, 600, 0));
    setTimeout(() => { console.log('stream ' + path.join(out, 'stream.bin') + ', video ' + vf.path); process.exit(0); }, 100);
});
