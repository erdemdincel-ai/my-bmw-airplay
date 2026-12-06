'use strict';
/**
 * Link between the app and the native receiver tool (mybmw-airplayd, native/airplayd).
 *
 * The tool runs as a root service and writes its state, as one JSON object, to
 * STATUS_FILE (world-readable). The app asks it to start or stop by writing a
 * one-word request to CONTROL_FILE in the tool's group-writable runtime folder.
 *
 *   status:  { "state": "stopped|starting|waiting|connected|streaming|error",
 *              "name": "BMW 3 Series", "device": "iPhone de Erdem",
 *              "width": 1920, "height": 1080, "fps": 30,
 *              "video": "/dev/shm/mgu-video-mybmw_airplay", "error": "...", "ts": 1733500000000 }
 *   control: "start" | "stop"
 *   hud:     "on <ms>" | "off <ms>" in HUD_FILE, rewritten by the app every HUD_EVERY_MS: the
 *            picture also on the head-up display (cluster-render's "hud" target, 800 x 480 or
 *            480 x 240). The tool shows it only while the newest line is "on" and younger than
 *            HUD_TIMEOUT_MS; anything else (no file, "off", stale) turns the HUD off at once.
 *            The line may carry the driver's framing: "on <ms> zoom=120 dx=0 dy=-10" (percent;
 *            dx, dy: of the display's width and height, right and down).
 *   cluster: the same in CLUSTER_FILE, for the instrument cluster (cluster-render's "map" target,
 *            the area under the gauges, 1088 x 480).
 *   status.hud, status.cluster: { "state": "off|on|unavailable", "size": "800x480", "fps": 10, "error": "..." }
 *
 * Stage A ships the app only: without the tool installed, state is "missing".
 */
const fs = require('fs');

const RUN = '/run/mybmw-airplay';
const STATUS_FILE = RUN + '/status.json';
const CONTROL_FILE = RUN + '/control';
const HUD_FILE = RUN + '/hud';
const CLUSTER_FILE = RUN + '/cluster';
const HUD_EVERY_MS = 500;
const HUD_TIMEOUT_MS = 1500;
const STALE_MS = 10000;        // the tool rewrites its status at least every 2 s

function read(demo) {
    if (demo === 'waiting') return { state: 'waiting', name: 'BMW (demo)', demo: true };
    if (demo === 'connected') return { state: 'streaming', name: 'BMW (demo)', device: 'iPhone (demo)', width: 1920, height: 1080, fps: 30, demo: true };
    let s;
    try { s = JSON.parse(fs.readFileSync(STATUS_FILE, 'utf8')); } catch (e) {
        return { state: fs.existsSync(RUN) ? 'stopped' : 'missing' };
    }
    if (!s || typeof s.state !== 'string') return { state: 'error', error: 'bad status file' };
    if (s.ts && Date.now() - s.ts > STALE_MS && s.state !== 'stopped') return { state: 'error', error: 'receiver not answering' };
    return s;
}

function request(word, log) {
    try { fs.writeFileSync(CONTROL_FILE, word + '\n'); return true; } catch (e) {
        if (log) log.warn('control ' + word + ': ' + e.message);
        return false;
    }
}

const warned = {};
function beat(file, name, on, log, view) {
    const v = view ? ' zoom=' + (view.zoom | 0) + ' dx=' + (view.dx | 0) + ' dy=' + (view.dy | 0) + (view.bright !== undefined ? ' bright=' + (view.bright | 0) : '') : '';
    try { fs.writeFileSync(file, (on ? 'on ' : 'off ') + Date.now() + v + '\n'); warned[name] = false; return true; } catch (e) {
        if (log && !warned[name] && fs.existsSync(RUN)) { log.warn(name + ': ' + e.message); warned[name] = true; }
        return false;
    }
}
function hud(on, log, view) { return beat(HUD_FILE, 'hud', on, log, view); }
function cluster(on, log, view) { return beat(CLUSTER_FILE, 'cluster', on, log, view); }

module.exports = { read, request, hud, cluster, STATUS_FILE, CONTROL_FILE, HUD_FILE, CLUSTER_FILE, HUD_EVERY_MS, HUD_TIMEOUT_MS };
