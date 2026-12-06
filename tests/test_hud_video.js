'use strict';
// node tests/test_hud_video.js - the HUD video layer: made only while allowed, dropped the moment it
// is not, frames of the right size at the test rate, both HUD sizes (800x480, F Series 480x240).
const assert = require('assert');
const path = require('path');
const EventEmitter = require('events');

const app = path.join(__dirname, '..', 'apps', 'mybmw_airplay');
const calls = [];
class FakeCR extends EventEmitter {
    constructor() { super(); this.ready = false; this.targets = ''; this.n = 0; }
    connect() { calls.push('connect'); }
    video(o) { calls.push('video ' + o.target + ' ' + o.vw + 'x' + o.vh); this.size = o.vw * o.vh * 3 / 2; return 7; }
    frame(ref, buf) { assert.strictEqual(ref, 7); assert.strictEqual(buf.length, this.size); this.n++; return true; }
    drop(ref) { calls.push('drop ' + ref); }
    close() {}
}
require.cache[require.resolve(path.join(app, 'cluster_render_client'))] = { exports: { ClusterRender: FakeCR } };
const HudVideo = require(path.join(app, 'hud_video'));
const log = { info() {}, warn() {} };

assert.deepStrictEqual(HudVideo.parseSize('map:1088x480,panel:1920x720,hud:800x480', 'hud'), { w: 800, h: 480 });
assert.deepStrictEqual(HudVideo.parseSize('hud:480x240', 'hud'), { w: 480, h: 240 });
assert.strictEqual(HudVideo.parseSize('map:1088x480', 'hud'), null);

const hud = HudVideo.create(log);
hud.update(false, 'test');
assert.deepStrictEqual(calls, [], 'not allowed: nothing connects');
hud.update(true, 'test');
assert.strictEqual(hud.info().state, 'waiting');
// the service answers
const cr = (() => { let c; const orig = FakeCR.prototype.connect; FakeCR.prototype.connect = function () { c = this; orig.call(this); }; return () => c; })();
const hud2 = HudVideo.create(log);
hud2.update(true, 'test');
const c = cr();
c.ready = true; c.targets = 'map:1088x480,hud:800x480'; c.emit('ready');
hud2.update(true, 'test');
assert.ok(calls.indexOf('video hud 800x480') >= 0, 'video layer on the hud target: ' + calls.join(', '));
c.emit('layer', 7, 'shown', '');
assert.strictEqual(hud2.info().state, 'on');
setTimeout(() => {
    assert.ok(c.n >= 10 && c.n <= 20, 'about 15 frames in a second: ' + c.n);
    hud2.update(false, 'test');                                  // the car moves
    assert.strictEqual(calls[calls.length - 1], 'drop 7', 'dropped at once');
    const n = c.n;
    setTimeout(() => {
        assert.strictEqual(c.n, n, 'no frame after the drop');
        assert.strictEqual(hud2.info().state, 'off');
        // the F Series HUD's size
        c.targets = 'hud:480x240'; c.emit('ready');
        hud2.update(true, 'test');
        assert.strictEqual(calls[calls.length - 1], 'video hud 480x240');
        hud2.update(true, null);                                 // the test stopped
        assert.strictEqual(calls[calls.length - 1], 'drop 7');
        hud.close(); hud2.close();
        console.log('hud_video ok');
        process.exit(0);
    }, 300);
}, 1000);

// the instrument cluster: the same test picture on cluster-render's "map" target
calls.length = 0;
const cl = HudVideo.create(log, null, 'map');
cl.update(true, 'test');
cr().ready = true; cr().targets = 'map:1088x480,panel:1920x720,hud:800x480'; cr().emit('ready');
cl.update(true, 'test');
assert.ok(calls.indexOf('video map 1088x480') >= 0, 'cluster test picture on map 1088x480: ' + calls.join(', '));
cl.update(false, 'test');
assert.ok(calls.indexOf('drop 7') >= 0, 'dropped when not allowed');
cl.close();
console.log('hud_video cluster ok');
