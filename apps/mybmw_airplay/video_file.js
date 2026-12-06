'use strict';
/**
 * video_file.js - writes I420 frames into a renderer video file (idrive7-apps kit/renderd/PROTOCOL.md,
 * "Video"; the Store's mgu-render reads the same): a 64-byte header, then nslot frames of w*h*3/2.
 *
 *   const vf = VideoFile.open('/dev/shm/mgu-video-mybmw_airplay-test', 1280, 720, 3);
 *   vf.write(i420)      // fills slot (slot + 1) % nslot, then sets slot, then seq + 1
 *   vf.close(remove)
 *
 * Used by the centre-screen test picture (stage B), from the app itself; the receiver (native/airplayd)
 * writes its own file the same way.
 */
const fs = require('fs');

const MAGIC = 0x4656474d;   // "MGVF"
const HEAD = 64;

function open(path, w, h, nslot, matrix) {
    if (w & 1 || h & 1 || w < 16 || h < 16 || w > 2048 || h > 2048) throw new Error('bad video size ' + w + 'x' + h);
    nslot = nslot || 3;
    const frame = w * h * 3 / 2;
    // a regular file of ours, never through a link (the renderer opens it without following one)
    try { const st = fs.lstatSync(path); if (!st.isFile()) throw new Error(path + ' is not a regular file'); } catch (e) { if (e.code !== 'ENOENT') throw e; }
    const fd = fs.openSync(path, 'w+', 0o644);
    fs.ftruncateSync(fd, HEAD + nslot * frame);
    const head = Buffer.alloc(HEAD);
    head.writeUInt32LE(MAGIC, 0); head.writeUInt32LE(1, 4); head.writeUInt32LE(w, 8); head.writeUInt32LE(h, 12);
    head.writeUInt32LE(0, 16); head.writeUInt32LE(0, 20); head.writeUInt32LE(nslot, 24);
    head.writeUInt32LE(matrix === 709 ? 1 : 0, 28); head.writeUInt32LE(0, 32);
    fs.writeSync(fd, head, 0, HEAD, 0);
    let seq = 0, slot = 0;
    const word = Buffer.alloc(4);
    return {
        path, w, h, nslot,
        write(i420) {
            if (i420.length !== frame) throw new Error('frame of ' + i420.length + ' bytes, not ' + frame);
            const next = (slot + 1) % nslot;
            fs.writeSync(fd, i420, 0, frame, HEAD + next * frame);
            slot = next; word.writeUInt32LE(slot, 0); fs.writeSync(fd, word, 0, 4, 20);
            seq++; word.writeUInt32LE(seq >>> 0, 0); fs.writeSync(fd, word, 0, 4, 16);
            return seq;
        },
        close(remove) {
            try { fs.closeSync(fd); } catch (e) { /* closed */ }
            if (remove) try { fs.unlinkSync(path); } catch (e) { /* gone */ }
        },
    };
}

/* A 4:2:0 atlas (Y, then U and V side by side in h/2 rows: cluster-render's frames, hud_video.js) as
 * I420 planes (Y, U, V), into out. */
function atlasToI420(atlas, w, h, out) {
    const ySize = w * h, cw = w >> 1, ch = h >> 1;
    atlas.copy(out, 0, 0, ySize);
    for (let y = 0; y < ch; y++) {
        const row = ySize + y * w;
        atlas.copy(out, ySize + y * cw, row, row + cw);
        atlas.copy(out, ySize + cw * ch + y * cw, row + cw, row + w);
    }
    return out;
}

module.exports = { open, atlasToI420, MAGIC, HEAD };
