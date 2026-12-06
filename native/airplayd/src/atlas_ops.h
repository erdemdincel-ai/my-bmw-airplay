// SPDX-License-Identifier: GPL-3.0-or-later
/* 4:2:0 atlases (cluster-render's frames and the MSDK decoder's output: the
 * Y plane w x h, then U and V side by side, w/2 each, in h/2 rows). */
#ifndef AIRPLAYD_ATLAS_OPS_H
#define AIRPLAYD_ATLAS_OPS_H

#include <stddef.h>
#include <stdint.h>
#include <vector>

namespace apd {

inline size_t atlas_bytes(uint32_t w, uint32_t h) { return size_t(w) * (h + h / 2); }

/* The atlas as I420 (Y, U, V planes), into dst (w*h*3/2 bytes). */
void atlas_to_i420(const uint8_t *src, uint32_t w, uint32_t h, uint8_t *dst);

/* src (sw x sh) scaled into dst (dw x dh, resized) keeping its aspect,
 * centred, the rest black; each output sample the average of the 2x2
 * source samples nearest its centre. All sizes even. */
void atlas_fit(const uint8_t *src, uint32_t sw, uint32_t sh, std::vector<uint8_t> *dst, uint32_t dw, uint32_t dh);
/* The driver's framing (the app's settings): atlas_fit's rect zoomed by zoom
 * percent about its centre, then moved by dx, dy percent of dw, dh (right,
 * down); what falls outside dw x dh is cut. 100, 0, 0: atlas_fit. */
struct View {
    int zoom = 100, dx = 0, dy = 0;
    int bright = 100;   // percent: the picture dimmed toward black (the HUD at night)
};
/* The picture at pct percent of its brightness (Y toward 16, U and V toward
 * 128, so the colours keep their hue). 100: unchanged. */
void atlas_dim(std::vector<uint8_t> *a, uint32_t w, uint32_t h, int pct);
void atlas_fit_view(const uint8_t *src, uint32_t sw, uint32_t sh, std::vector<uint8_t> *dst, uint32_t dw, uint32_t dh,
                    const View &v);

/* A test picture: colour bars and a white box at position t (0..1). */
void atlas_test(std::vector<uint8_t> *dst, uint32_t w, uint32_t h, double t);

}  // namespace apd

#endif
