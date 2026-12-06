'use strict';
// node tests/test_french.js - the French texts: every English text of the app has its French, and
// every French text that can be drawn on the canvas has all its letters in the kit's Latin atlases
// (kit/localization/fonts/es, which the French package carries: build.py). Texts of the HMI alone
// (menus, settings: drawn by the car's own fonts) are in HMI_ONLY and may use any letter.
const assert = require('assert');
const fs = require('fs');
const path = require('path');

const ROOT = path.join(__dirname, '..');
const fr = JSON.parse(fs.readFileSync(path.join(ROOT, 'kit/runtime/locales/fr.json'), 'utf8'));
const HMI_ONLY = new Set(['Show AirPlay screen', 'Start receiver', 'Stop receiver', 'HUD test picture', 'Stop the HUD test picture',
    'Parked only (hides the picture while driving)', 'Also on the head-up display (stopped, in P)', 'Start the receiver with the app',
    'Colour theme', 'Demo status', 'Centre screen test picture', 'Stop the centre screen test picture',
    'Receiver self-test (no iPhone)', 'Stop the self-test',
    // the Diagnostics screen (HMI list rows)
    'Diagnostics', 'Receiver', 'receiver', 'Detail', 'Interfaces', 'Ports in use', 'Renderer', 'none (software drawing)',
    'old dialect', 'not connected', 'on screen', 'in front', 'Renderer error', 'Videos named', 'Test picture file', 'app',
    'last run', 'not run yet', 'yes', 'no', 'Receiver log', 'absent', 'not a regular file', 'no video header',
    'Car hotspot', 'On the Wi-Fi', 'nobody', 'AirPlay searches (received/answered)',
    // settings (HMI lists)
    'Also on the instrument cluster (stopped, in P)', 'Centre screen: size', 'Centre screen: height (+ up, - down)',
    'Centre screen: sideways (+ right, - left)', 'HUD: size', 'HUD: height (+ up, - down)', 'HUD: sideways (+ right, - left)',
    'Cluster: size', 'Cluster: height (+ up, - down)', 'Cluster: sideways (+ right, - left)', 'Picture shown', 'Sound',
    'Settings and tests', 'Where the picture shows (2 at most)', 'Centre screen', 'Head-up display', 'Instrument cluster',
    'Centre screen + HUD', 'Centre screen + cluster', 'HUD + cluster', 'HUD: brightness',
    'Cluster test picture', 'Stop the cluster test picture']);

// the letters of every family and size of the atlases the French package draws with
const letters = {};
for (const family of ['label', 'bold']) {          // the families the app draws text with
    const atlas = JSON.parse(fs.readFileSync(path.join(ROOT, 'kit/localization/fonts/es', family + '.json'), 'utf8'));
    for (const s of atlas.sizes.filter((z) => z.glyphs[97])) {      // the text sizes (not the digits-only ones)
        const set = new Set(Object.keys(s.glyphs).map((c) => String.fromCodePoint(Number(c))));
        letters[family] = letters[family] ? new Set([...letters[family]].filter((c) => set.has(c))) : set;
    }
}
let drawn = 0;
for (const [en, text] of Object.entries(fr)) {
    if (HMI_ONLY.has(en)) continue;
    drawn++;
    for (const family of Object.keys(letters)) {
        const missing = [...text].filter((c) => !letters[family].has(c));
        assert.deepStrictEqual(missing, [], family + ': "' + text + '" (' + en + ') has letters the atlas lacks: ' + missing.join(' '));
    }
}

// every text the app writes through t() or draws, and every label of app.json, has a French row
const app = path.join(ROOT, 'apps/mybmw_airplay');
const src = ['main.js', 'drive_gate.js', 'hud_video.js', 'status.js', 'center_test.js', 'diag.js'].map((f) => fs.readFileSync(path.join(app, f), 'utf8')).join('\n');
const used = new Set();
for (const m of src.matchAll(/\bt\('([^']+)'\)/g)) used.add(m[1]);
for (const m of src.matchAll(/cv\.text\('([^']+)'/g)) used.add(m[1]);
for (const m of src.matchAll(/^\s+\w+: '([^']+)',$/gm)) used.add(m[1]);          // TEXT table
for (const m of src.matchAll(/return '([a-z][^']+)';/g)) used.add(m[1]);          // drive_gate why()
for (const m of src.matchAll(/error = '([a-z][^']+)'/g)) used.add(m[1]);           // hud_video errors
for (const m of src.matchAll(/error: '([a-z][a-z ]+)' }/g)) used.add(m[1]);                 // status.js errors
// the receiver's (native/airplayd) errors the app shows: st.error / hud error strings it writes
const native = ['main.cpp', 'receiver.cpp', 'pipeline.cpp', 'hud_feed.cpp'].map((f) =>
    fs.readFileSync(path.join(ROOT, 'native/airplayd/src', f), 'utf8')).join('\n');
for (const m of native.matchAll(/(?:\*err|st\.error|st_\.error) = "([^"]+)"/g)) used.add(m[1]);
for (const m of native.matchAll(/set\("unavailable", "([^"]+)"\)/g)) used.add(m[1]);
const spec = JSON.parse(fs.readFileSync(path.join(app, 'app.json'), 'utf8'));
used.add(spec.title);
for (const s of spec.screens) {
    used.add(s.title);
    for (const b of s.buttons || []) used.add(b[1]);
    for (const i of s.items || []) if (i[2]) used.add(i[2]);
}
for (const s of spec.settings) { used.add(s.label); for (const o of s.options || []) used.add(o[1]); }
const untranslated = [...used].filter((s) => !Object.prototype.hasOwnProperty.call(fr, s));
assert.deepStrictEqual(untranslated, [], 'no French for: ' + untranslated.join(' | '));
console.log('french ok: ' + Object.keys(fr).length + ' texts, ' + drawn + ' checked against the atlases, ' + used.size + ' used by the app');
