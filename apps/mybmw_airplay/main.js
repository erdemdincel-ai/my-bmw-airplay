'use strict';
/**
 * My Bmw AirPlay - the centre screen as an AirPlay receiver.
 *
 * Stage A (this version): the tile, the menu and the AirPlay waiting screen.
 * The receiver itself is a root tool (native/airplayd, stage C); the picture goes
 * through the renderer's video surface (stage B). Until those exist the app shows
 * "Receiver not installed" and the demo setting can show the other states.
 *
 * Screens:
 *   MAIN  HMI list: Show AirPlay screen, Start / Stop receiver, status, every setting.
 *   VIEW  the whole display: the waiting screen, later the iPhone's picture.
 *
 * Head-up display (setting "hudMirror", off by default): the receiver also puts the picture on
 * the HUD, only while drive_gate.js allows it (a standstill held 3 s, in P, a live speed signal).
 * The app tells the receiver twice a second (status.js hud); without that the receiver turns it off.
 */
const mgu = require('./kit/mgu');
const Gate = require('./drive_gate');
const Status = require('./status');

const W = 1600, H = 520;

const TEXT = {
    missing: 'Receiver not installed',
    stopped: 'Receiver stopped',
    starting: 'Starting receiver...',
    waiting: 'Waiting for an iPhone',
    connected: 'iPhone connected',
    streaming: 'Showing iPhone',
    error: 'Receiver error',
};

mgu.run({
    async start(ctx) {
        const { ui, settings, log } = ctx;
        const gate = Gate.watch(ctx, log);
        const driving = () => settings.get('parkedOnly') !== false && gate.moving();

        // the HUD: wanted (setting) and allowed (standstill, P); sent every HUD_EVERY_MS, so a
        // speed above 0.5 km/h turns it off within half a second at the latest
        let hudOn = null;
        function hudTick() {
            const want = settings.get('hudMirror') === true;
            const on = want && gate.hudAllowed();
            if (on !== hudOn) { log.info('hud ' + (on ? 'on' : 'off') + (want && !on ? ' (' + gate.why() + ')' : '')); hudOn = on; }
            Status.hud(on, log);
        }
        hudTick();
        setInterval(hudTick, Status.HUD_EVERY_MS);
        function hudLine() {
            if (settings.get('hudMirror') !== true) return '';
            if (st.hud && st.hud.state === 'unavailable') return 'Head-up display: unavailable' + (st.hud.error ? ' (' + st.hud.error + ')' : '');
            return hudOn ? 'Head-up display: on' : 'Head-up display: held off (' + gate.why() + ')';
        }
        let st = Status.read(settings.get('demo'));
        let lastState = null;

        function poll() {
            st = Status.read(settings.get('demo'));
            if (st.state !== lastState) { log.info('receiver ' + st.state + (st.error ? ' (' + st.error + ')' : '')); lastState = st.state; }
        }

        function running() { return ['starting', 'waiting', 'connected', 'streaming'].indexOf(st.state) >= 0; }

        function menu() {
            poll();
            const line = TEXT[st.state] || st.state;
            ui.text('MENU_STATUS', 'Status: ' + line + (st.device ? ' - ' + st.device : '') + (st.error ? ' (' + st.error + ')' : ''));
            ui.text('MENU_NAME', st.name ? 'On the iPhone: Control Centre > Screen Mirroring > ' + st.name : '');
            ui.text('MENU_HUD', hudLine());
            ui.text('BTN_TOGGLE', running() ? 'Stop receiver' : 'Start receiver');
        }
        menu();
        setInterval(() => { if (ui.isVisible('MAIN')) menu(); }, 2000);
        settings.onChange(() => menu());

        ui.onClick('BTN_SHOW', () => ui.open('VIEW'));
        ui.onClick('BTN_BACK_MENU', () => ui.open('MAIN'));
        ui.onClick('BTN_TOGGLE', () => {
            if (st.state === 'missing') { log.warn('toggle: no receiver tool installed'); return menu(); }
            Status.request(running() ? 'stop' : 'start', log);
            setTimeout(menu, 500);
        });
        if (settings.get('autoStart') !== false && st.state === 'stopped') Status.request('start', log);

        // the waiting screen (stage B puts the iPhone's picture here, from the renderer's video surface)
        let t0 = Date.now();
        ctx.loop('VIEW', 10, () => {
            poll();
            const t = ctx.theme();
            const cv = ctx.canvas(W, H).clear(t.bg);
            const cx = W / 2, now = (Date.now() - t0) / 1000;
            if (driving()) {
                cv.text('Parked only', cx, 250, 56, t.warn, { align: 'center', font: 'bold' });
                cv.text('The picture comes back when the car stops', cx, 310, 28, t.dim, { align: 'center', font: 'label' });
                return ui.image('VIEW_GFX', cv);
            }
            // AirPlay mark: a screen with a triangle under it, and rings pulsing while waiting
            const col = st.state === 'error' || st.state === 'missing' ? t.warn : t.accent;
            if (st.state === 'waiting') {
                for (let i = 0; i < 3; i++) {
                    const p = (now * 0.5 + i / 3) % 1;
                    const a = ('0' + Math.round((1 - p) * 160).toString(16)).slice(-2);
                    cv.arc(cx, 190, 88 + p * 50, 92 + p * 50, 0, 360, col.slice(0, 7) + a);
                }
            }
            cv.strokeRoundRect(cx - 80, 130, 160, 105, 14, 6, col);
            cv.quad([[cx, 200], [cx + 46, 262], [cx - 46, 262], [cx, 200]], col);
            const title = TEXT[st.state] || st.state;
            cv.text(title, cx, 340, 52, t.text, { align: 'center', font: 'bold' });
            let sub = '';
            if (st.state === 'waiting') sub = 'iPhone: Control Centre > Screen Mirroring > ' + (st.name || 'My Bmw AirPlay');
            else if (st.state === 'streaming' || st.state === 'connected') sub = (st.device || 'iPhone') + (st.width ? '  |  ' + st.width + ' × ' + st.height : '');
            else if (st.state === 'missing') sub = 'Install the "AirPlay receiver" tool from the Store (coming in a later version)';
            else if (st.state === 'stopped') sub = 'Start it from the menu';
            else if (st.error) sub = st.error;
            if (sub) cv.text(sub, cx, 395, 28, t.dim, { align: 'center', font: 'label' });
            const hl = hudLine();
            if (hl) cv.text(hl, cx, 450, 24, hudOn ? t.accent : t.dim, { align: 'center', font: 'label' });
            if (st.demo) cv.text('DEMO', W - 30, 40, 22, t.dim, { align: 'right', font: 'bold' });
            return ui.image('VIEW_GFX', cv);
        });
    },
});
