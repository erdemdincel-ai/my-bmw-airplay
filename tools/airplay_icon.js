'use strict';
// node tools/airplay_icon.js apps/mybmw_airplay/icon.png - the tile icon (140 x 140, transparent):
// the AirPlay mark, white line art with the accent triangle, in the style of kit/tools/make_icon.js.
const fs = require('fs');
const path = require('path');
const { Canvas } = require(path.join(__dirname, '..', 'kit', 'runtime', 'canvas'));
const W = '#ffffff', A = '#2a8cff';
const c = new Canvas(140, 140);
// the screen: an open frame, its bottom edge left open where the triangle stands
c.fillRect(20, 24, 100, 7, W);          // top
c.fillRect(20, 24, 7, 72, W);           // left
c.fillRect(113, 24, 7, 72, W);          // right
c.fillRect(20, 89, 30, 7, W);           // bottom, left of the triangle
c.fillRect(90, 89, 30, 7, W);           // bottom, right of it
c.triangle([[70, 80], [100, 118], [40, 118]], A);
fs.writeFileSync(process.argv[2] || 'icon.png', c.png(9));
