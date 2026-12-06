'use strict';
/**
 * drive_gate.js - when the picture may show: the centre screen parked only, the head-up display
 * strictly at a standstill.
 *
 *   const gate = require('./drive_gate').watch(ctx, log);
 *   gate.moving()     // above 3 km/h (as kit/parked.js): the centre screen hides the picture
 *   gate.hudAllowed() // the HUD may show the picture: see below
 *   gate.why()        // why the HUD is held off, for the status line
 *
 * The HUD is allowed only while ALL hold:
 *   - a real speed was read (no speed signal, a VM or a bench: never),
 *   - the speed is below 0.5 km/h, and has been for HOLD_MS on end,
 *   - the selector is in P, once the car has sent its selector position (DataPowerTrain2); any
 *     other value, unknown ones included, holds the HUD off. A car that never sends it is judged
 *     on the speed alone (a manual that sends it without a P never gets the HUD: the safe side),
 *   - the speed signal is not quiet: no reading for QUIET_MS counts as moving.
 * Any reading above 0.5 km/h, or the selector leaving P, ends it at once (the next 100 ms tick of
 * the app at the latest), and the hold starts over.
 *
 * The native receiver enforces the same on its side: it shows the HUD only while the app keeps
 * writing "on" to /run/mybmw-airplay/hud (status.js hud()), at least once a second, and drops it
 * after HUD_TIMEOUT_MS without (a crashed or stopped app turns the HUD off).
 */
const MAX_KMH = 3;              // centre screen: as kit/parked.js
const STILL_KMH = 0.5;          // HUD: standing
const HOLD_MS = 3000;           // HUD: standing this long first
const QUIET_MS = 5000;          // a speed signal quiet this long counts as moving (for the HUD)

function watch(ctx, log) {
    let speed = null, speedAt = 0, stillSince = null, stage, stageSeen = false;
    const now = () => Date.now();
    function onSpeed(k) {
        speed = k; speedAt = now();
        if (k >= STILL_KMH) stillSince = null;
        else if (stillSince === null) stillSince = speedAt;
    }
    ctx.signals.watch('de.bmw.infotainment.vehicle.Vehicle2', '1', {
        statusCarSpeed2: (v) => {
            const k = v && v.speedVehicleCentreOfGravity;
            if (typeof k === 'number' && k !== 65535) onSpeed(k * 0.015625);
        },
    }, log, { pollMs: 1000 }).then((s) => log && log.info('drive gate: speed ' + (s.error ? 'error: ' + s.error : 'subscribed')));
    ctx.signals.watch('de.bmw.infrastructure.VehicleInformation', '1', {
        DataPowerTrain2: (v) => {
            const x = v && v.statusGearSelectionDrive;
            const n = typeof x === 'number' ? x : { N: 1, R: 2, P: 3, NP: 4 }[x] || (/^_\d$/.test(String(x)) ? 4 + Number(String(x).slice(1)) : undefined);
            stageSeen = true;           // the car sends it: from now on only P lets the HUD on
            stage = n === 3 ? 'P' : n === 1 ? 'N' : n === 2 ? 'R' : n === 4 ? 'NP' : n === undefined ? undefined : 'D';
            if (stage !== 'P') stillSince = null;   // anything else, initialising and unknown values too
        },
    }, log, { pollMs: 1000 }).then((s) => log && log.info('drive gate: selector ' + (s.error ? 'error: ' + s.error : 'subscribed')));

    function why() {
        if (speed === null) return 'no speed signal';
        if (now() - speedAt > QUIET_MS) return 'speed signal quiet';
        if (speed >= STILL_KMH) return 'car moving';
        if (stageSeen && stage !== 'P') return 'selector not in P';
        if (stillSince === null || now() - stillSince < HOLD_MS) return 'waiting for a standstill';
        return '';
    }
    return {
        moving: () => speed !== null && speed > MAX_KMH,
        speed: () => speed,
        hudAllowed: () => why() === '',
        why,
    };
}

module.exports = { watch, MAX_KMH, STILL_KMH, HOLD_MS, QUIET_MS };
