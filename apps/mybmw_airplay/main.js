'use strict';
/**
 * My Bmw AirPlay - the centre screen as an AirPlay receiver.
 *
 * The receiver is a root tool (mybmw-airplayd, native/airplayd): it advertises itself on the car's
 * Wi-Fi, takes the iPhone's mirroring stream, decodes it on the GPU and writes the picture to a
 * renderer video file, which VIEW draws (op 19). The app starts and stops it and reads its state
 * (status.js). Its self-test plays a clip through the same decoder and screens, without an iPhone.
 * Without the tool the app shows "Receiver not installed"; the demo setting shows the other states.
 *
 * Screens:
 *   MAIN  HMI list: Show AirPlay screen, test pictures, Start / Stop receiver, self-test, status,
 *         network, HUD, settings.
 *   VIEW  the whole display: the waiting screen, or the iPhone's picture.
 *   DIAG  what to read out after a car test: receiver, network, renderer, video files, the
 *         receiver's newest log lines (diag.js).
 *
 * Head-up display (setting "screens" naming it; the centre screen alone by default): the picture also on the HUD, only while
 * drive_gate.js allows it (a standstill held 3 s, in P, a live speed signal), as a video layer of
 * cluster-render (hud_video.js). The HUD test picture checks that path from the app; the
 * receiver is told twice a second whether it may use the HUD (status.js hud), and turns it off
 * without that.
 *
 * Texts: written in English here, shown in French from kit/runtime/locales/fr.json (the package is
 * built with --language fr, mgu-repo.json). Every text drawn on the canvas uses only letters of the
 * kit's Latin atlases with accents (tests/test_french.js checks it).
 */
const mgu = require('./kit/mgu');
const { t } = require('./kit/i18n');
const Gate = require('./drive_gate');
const Status = require('./status');
const HudVideo = require('./hud_video');
const CenterTest = require('./center_test');
const { setVideo } = require('./kit/record');
const Diag = require('./diag');

const VIDEO_ID = 1;
const RECEIVER_VIDEO = '/dev/shm/mgu-video-mybmw_airplay';

const W = 1600, H = 520;

const TEXT = {
    missing: 'Receiver not installed',
    stopped: 'Receiver stopped',
    starting: 'Starting receiver',
    waiting: 'Waiting for an iPhone',
    connected: 'iPhone connected',
    streaming: 'Showing the iPhone',
    error: 'Receiver error',
};

mgu.run({
    async start(ctx) {
        const { ui, settings, log } = ctx;
        const gate = Gate.watch(ctx, log);
        const driving = () => settings.get('parkedOnly') !== false && gate.moving();
        const hud = HudVideo.create(log);
        let hudTest = false;
        let centerTest = false;
        const center = CenterTest.create(log);
        let st = Status.read(settings.get('demo'));
        let lastState = null;

        // the HUD: wanted (setting) and allowed (standstill, P), checked every HUD_EVERY_MS, so a
        // speed above 0.5 km/h takes the picture off within half a second at the latest
        // the displays the driver picked (setting "screens", two at most): centre, hud, cluster
        const on_ = (which) => String(settings.get('screens') || 'center').split('_').indexOf(which) >= 0;

        // the driver's framing of each display (settings: size, height, sideways, in percent)
        function view(which) {
            const n = (k, d) => { const v = parseInt(settings.get(which + k), 10); return isNaN(v) ? d : v; };
            const v = { zoom: n('Zoom', 100), dx: n('Right', 0), dy: -n('Up', 0) };
            if (which === 'hud') v.bright = n('Bright', 100);
            return v;
        }

        // the instrument cluster: the same gate as the HUD (parked, in P)
        // its test picture comes from the app (hud_video.js on the "map" target), whatever displays are chosen
        const clv = HudVideo.create(log, null, 'map');
        let clusterTest = false;
        let clusterOn = null;
        function clusterTick() {
            const want = on_('cluster') || clusterTest;
            const on = want && gate.hudAllowed();
            if (on !== clusterOn) { log.info('cluster ' + (on ? 'allowed' : 'off') + (want && !on ? ' (' + gate.why() + ')' : '')); clusterOn = on; }
            Status.cluster(on && !clusterTest, log, view('cluster'));
            clv.update(on, clusterTest ? 'test' : null);
        }
        function clusterLine() {
            if (!on_('cluster') && !clusterTest) return '';
            const c = st.cluster || {};
            if (!clusterOn) return t('Cluster') + ' : ' + t('held off') + ' (' + t(gate.why()) + ')';
            if (clusterTest) {
                const h = clv.info();
                if (h.state === 'on') return t('Cluster') + ' : ' + t('test picture') + ' ' + h.size + ', ' + h.fps + ' ' + t('frames/s');
                return t('Cluster') + ' : ' + t(h.state) + (h.error ? ' (' + t(h.error) + ')' : '');
            }
            if (c.state === 'unavailable') return t('Cluster') + ' : ' + t('unavailable') + (c.error ? ' (' + t(c.error) + ')' : '');
            if (c.state === 'on') return t('Cluster') + ' : ' + t('iPhone picture') + ' ' + c.size + ', ' + c.fps + ' ' + t('frames/s');
            return t('Cluster') + ' : ' + t('ready');
        }

        let hudOn = null;
        function hudTick() {
            const want = on_('hud') || hudTest;
            const on = want && gate.hudAllowed();
            if (on !== hudOn) { log.info('hud ' + (on ? 'allowed' : 'off') + (want && !on ? ' (' + gate.why() + ')' : '')); hudOn = on; }
            Status.hud(on && !hudTest, log, view('hud'));    // the receiver's picture (stage C)
            hud.update(on, hudTest ? 'test' : null);         // the test picture, from the app
        }
        hudTick();
        clusterTick();
        setInterval(() => { hudTick(); clusterTick(); }, Status.HUD_EVERY_MS);

        function hudLine() {
            if (!on_('hud') && !hudTest) return '';
            const h = hud.info();
            if (!hudOn) return t('HUD') + ' : ' + t('held off') + ' (' + t(gate.why()) + ')';
            if (hudTest) {
                if (h.state === 'on') return t('HUD') + ' : ' + t('test picture') + ' ' + h.size + ', ' + h.fps + ' ' + t('frames/s');
                return t('HUD') + ' : ' + t(h.state) + (h.error ? ' (' + t(h.error) + ')' : '');
            }
            if (st.hud && st.hud.state === 'unavailable') return t('HUD') + ' : ' + t('unavailable') + (st.hud.error ? ' (' + t(st.hud.error) + ')' : '');
            if (st.hud && st.hud.state === 'on') return t('HUD') + ' : ' + t('iPhone picture') + ' ' + st.hud.size + ', ' + st.hud.fps + ' ' + t('frames/s');
            return t('HUD') + ' : ' + t('ready');
        }

        function poll() {
            st = Status.read(settings.get('demo'));
            if (st.state !== lastState) { log.info('receiver ' + st.state + (st.error ? ' (' + st.error + ')' : '')); lastState = st.state; }
        }

        // where the iPhone finds the receiver: the car's Wi-Fi interface and address
        function netLine() {
            if (st.state === 'missing' || st.state === 'stopped' || st.demo || st.selftest) return '';
            if (st.iface) return t('Wi-Fi') + ' : ' + st.iface + ' ' + (st.ip || '') + (st.firewall && st.firewall.indexOf('error') === 0 ? ' (' + t('firewall') + ' : ' + st.firewall + ')' : '');
            const ifs = (st.interfaces || []).join(', ');
            return t('Wi-Fi') + ' : ' + t('none') + (ifs ? ' (' + ifs + ')' : '');
        }

        function running() { return ['starting', 'waiting', 'connected', 'streaming'].indexOf(st.state) >= 0; }

        function menu() {
            poll();
            const line = t(TEXT[st.state] || st.state);
            ui.text('MENU_STATUS', t('Status') + ' : ' + line + (st.device ? ' - ' + st.device : '') + (st.error ? ' (' + t(st.error) + ')' : ''));
            ui.text('MENU_NAME', st.name ? t('On the iPhone') + ' : ' + t('Screen Mirroring') + ' > ' + st.name : '');
            ui.text('MENU_NET', netLine());
            ui.text('MENU_HUD', hudLine());
            ui.text('MENU_CLUSTER', clusterLine());
            ui.text('BTN_SELFTEST', t(st.selftest ? 'Stop the self-test' : 'Receiver self-test (no iPhone)'));
            ui.text('BTN_TOGGLE', t(running() ? 'Stop receiver' : 'Start receiver'));
            ui.text('BTN_HUD_TEST', t(hudTest ? 'Stop the HUD test picture' : 'HUD test picture'));
            ui.text('BTN_CLUSTER_TEST', t(clusterTest ? 'Stop the cluster test picture' : 'Cluster test picture'));
            ui.text('BTN_CENTER_TEST', t(centerTest ? 'Stop the centre screen test picture' : 'Centre screen test picture'));
        }
        menu();
        setInterval(() => { if (ui.isVisible('MAIN') || ui.isVisible('SETUP')) menu(); }, 1000);
        settings.onChange(() => menu());

        ui.onClick('BTN_SHOW', () => ui.open('VIEW'));
        ui.onClick('BTN_SETUP', () => { menu(); ui.open('SETUP'); });
        ui.onClick('BTN_BACK_MENU', () => ui.open('MAIN'));
        ui.onClick('BTN_TOGGLE', () => {
            if (st.state === 'missing') { log.warn('toggle: no receiver tool installed'); return menu(); }
            Status.request(running() ? 'stop' : 'start', log);
            setTimeout(menu, 500);
        });
        // diagnostics: refreshed every second while shown, and written to the log when opened
        function diag(toLog) {
            const lines = Diag.lines({ st, gpu: ctx.gpuInfo ? ctx.gpuInfo() : null, center, live: liveSnap, t, appVersion: ctx.spec && ctx.spec.version });
            lines.forEach((l, i) => { if (i < Diag.ROWS) ui.text('DIAG_' + (i + 1), l); });
            for (let i = lines.length; i < Diag.ROWS; i++) ui.text('DIAG_' + (i + 1), '');
            if (toLog) lines.forEach((l) => log.info('diag: ' + l));
        }
        setInterval(() => { if (ui.isVisible('DIAG')) { poll(); diag(false); } }, 1000);
        ui.onClick('BTN_DIAG', () => { poll(); diag(true); ui.open('DIAG'); });
        ui.onClick('BTN_SELFTEST', () => {
            if (st.state === 'missing') { log.warn('self-test: no receiver tool installed'); return menu(); }
            const after = settings.get('autoStart') !== false ? 'start' : 'stop';
            Status.request(st.selftest ? after : 'selftest', log);
            if (!st.selftest) ui.open('VIEW');
            setTimeout(menu, 500);
        });
        ui.onClick('BTN_CENTER_TEST', () => {
            centerTest = !centerTest;
            log.info('centre test ' + (centerTest ? 'on' : 'off'));
            if (centerTest) ui.open('VIEW');
            menu();
        });
        ui.onClick('BTN_HUD_TEST', () => {
            hudTest = !hudTest;
            log.info('hud test ' + (hudTest ? 'on' : 'off'));
            hudTick();
            menu();
        });
        ui.onClick('BTN_CLUSTER_TEST', () => {
            clusterTest = !clusterTest;
            log.info('cluster test ' + (clusterTest ? 'on' : 'off'));
            clusterTick();
            menu();
        });
        if (settings.get('autoStart') !== false && st.state === 'stopped') Status.request('start', log);

        // the waiting screen, or the iPhone's picture from the receiver's video file
        const t0 = Date.now();
        let liveFile = null, liveSince = 0, liveSnap = null;
        // the test picture runs only while the AirPlay screen is shown and the car is parked
        setInterval(() => {
            center.run(centerTest && ui.isVisible('VIEW') && !driving());
            // for the diagnostics: the test file as the app and as the receiver (a root service) see it
            if (center.running()) {
                const mine = (st.shm || []).filter((x) => x.indexOf('mgu-video-mybmw_airplay-test') === 0);
                center.snap = { app: Diag.videoFile(center.path), shm: mine.length ? mine.join(', ') : (st.state === 'missing' ? '?' : 'absent') };
            }
        }, 250);
        ctx.loop('VIEW', 10, () => {
            poll();
            const th = ctx.theme();
            const cv = ctx.canvas(W, H).clear(th.bg);
            const cx = W / 2, now = (Date.now() - t0) / 1000;
            const bottom = H + (cv.extra || 0);
            const live = !driving() && (center.running() ? center.path : st.state === 'streaming' && (on_('center') || st.selftest) ? (st.video || RECEIVER_VIDEO) : null);
            if (live) {
                // the picture: the renderer draws the newest frame of the file, fitted in, aspect kept,
                // in the rect the driver's framing gives (size about the centre, then moved)
                setVideo(VIDEO_ID, live);
                if (live !== liveFile) { liveFile = live; liveSince = Date.now(); }
                // for the diagnostics: the picture's file and the renderer, as they were while it showed
                if (!liveSnap || Date.now() - liveSnap.at > 1000) {
                    const g = ctx.gpuInfo ? ctx.gpuInfo() : null;
                    liveSnap = { at: Date.now(), file: live, head: Diag.videoFile(live),
                        gpu: g ? { onScreen: g.onScreen, front: g.front, lastError: g.lastError, errors: g.errors, fps: g.fps, videos: g.videos } : null };
                }
                cv.fillRect(0, 0, W, bottom, '#000000');
                const v = view('center'), z = v.zoom / 100;
                const vw = Math.round(W * z), vh = Math.round(bottom * z);
                cv.video(VIDEO_ID, Math.round((W - vw) / 2 + W * v.dx / 100), Math.round((bottom - vh) / 2 + bottom * v.dy / 100), vw, vh, 0);
                if (!cv.videos) cv.text('The picture shows with the GPU renderer only', cx, 260, 28, th.dim, { align: 'center', font: 'label' });
                // the first 20 s: what the renderer says about the picture, to photograph if it stays black
                if (Date.now() - liveSince < 20000) {
                    const g = ctx.gpuInfo ? ctx.gpuInfo() : null;
                    const line = t('Video file') + ' : ' + Diag.videoFile(live) + '  |  ' + t('Renderer error') + ' : ' +
                        (g && g.lastError ? g.lastError : t('none')) + (g && g.fps !== null ? '  |  ' + g.fps + ' ' + t('frames/s') : '');
                    cv.fillRect(0, bottom - 44, W, 44, '#000000');
                    cv.text(line.slice(0, 150), 20, bottom - 14, 22, th.dim, { font: 'label', literal: true });
                }
                return ui.image('VIEW_GFX', cv);
            }
            liveFile = null;
            if (driving()) {
                cv.text('Parked only', cx, 250, 56, th.warn, { align: 'center', font: 'bold' });
                cv.text('The picture comes back when the car stops', cx, 310, 28, th.dim, { align: 'center', font: 'label' });
                return ui.image('VIEW_GFX', cv);
            }
            // AirPlay mark: a screen with a triangle under it, and rings pulsing while waiting
            const col = st.state === 'error' || st.state === 'missing' ? th.warn : th.accent;
            if (st.state === 'waiting') {
                for (let i = 0; i < 3; i++) {
                    const p = (now * 0.5 + i / 3) % 1;
                    const a = ('0' + Math.round((1 - p) * 160).toString(16)).slice(-2);
                    cv.arc(cx, 190, 88 + p * 50, 92 + p * 50, 0, 360, col.slice(0, 7) + a);
                }
            }
            cv.strokeRoundRect(cx - 80, 130, 160, 105, 14, 6, col);
            cv.quad([[cx, 200], [cx + 46, 262], [cx - 46, 262], [cx, 200]], col);
            cv.text(TEXT[st.state] || st.state, cx, 340, 52, th.text, { align: 'center', font: 'bold' });
            let sub = '';
            if (st.state === 'waiting') sub = t('On the iPhone') + ' : ' + t('Screen Mirroring') + ' > ' + (st.name || 'My Bmw AirPlay');
            else if (st.state === 'streaming' && !on_('center')) sub = t('The picture is on the displays chosen in the settings');
            else if (st.state === 'streaming' || st.state === 'connected') sub = (st.device || 'iPhone') + (st.width ? '  |  ' + st.width + ' x ' + st.height : '');
            else if (st.state === 'missing') sub = 'Install the receiver tool from the Store';
            else if (st.state === 'stopped') sub = 'Start it from the menu';
            else if (st.error) sub = t(st.error);
            if (sub) cv.text(sub, cx, 395, 28, th.dim, { align: 'center', font: 'label' });
            const hl = hudLine();
            if (hl) cv.text(hl, cx, 450, 24, hudOn ? th.accent : th.dim, { align: 'center', font: 'label' });
            const cl = clusterLine();
            if (cl) cv.text(cl, cx, 484, 24, clusterOn ? th.accent : th.dim, { align: 'center', font: 'label' });
            if (st.demo) cv.text('DEMO', W - 30, 40, 22, th.dim, { align: 'right', font: 'bold' });
            return ui.image('VIEW_GFX', cv);
        });
    },
});
