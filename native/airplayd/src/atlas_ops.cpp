// SPDX-License-Identifier: GPL-3.0-or-later
#include "atlas_ops.h"

#include <string.h>

namespace apd {

void atlas_to_i420(const uint8_t *src, uint32_t w, uint32_t h, uint8_t *dst)
{
    size_t ys = size_t(w) * h;
    uint32_t cw = w / 2, ch = h / 2;
    memcpy(dst, src, ys);
    uint8_t *u = dst + ys, *v = u + size_t(cw) * ch;
    for (uint32_t y = 0; y < ch; y++) {
        const uint8_t *row = src + ys + size_t(y) * w;
        memcpy(u + size_t(y) * cw, row, cw);
        memcpy(v + size_t(y) * cw, row + cw, cw);
    }
}

/* One plane: src (sw x sh, stride ss) into the rect (rx, ry, rw, rh) of dst
 * (stride ds). */
static void scale_plane(const uint8_t *src, uint32_t sw, uint32_t sh, size_t ss, uint8_t *dst, size_t ds, uint32_t rx,
                        uint32_t ry, uint32_t rw, uint32_t rh)
{
    if (!rw || !rh) return;
    std::vector<uint32_t> xs(rw);
    for (uint32_t x = 0; x < rw; x++) {
        uint32_t sx = uint32_t((uint64_t(2 * x + 1) * sw) / (2 * rw));
        xs[x] = sx + 1 < sw ? sx : (sw > 1 ? sw - 2 : 0);
    }
    for (uint32_t y = 0; y < rh; y++) {
        uint32_t sy = uint32_t((uint64_t(2 * y + 1) * sh) / (2 * rh));
        if (sy + 1 >= sh) sy = sh > 1 ? sh - 2 : 0;
        const uint8_t *r0 = src + size_t(sy) * ss, *r1 = sh > 1 ? r0 + ss : r0;
        uint8_t *out = dst + size_t(ry + y) * ds + rx;
        for (uint32_t x = 0; x < rw; x++) {
            uint32_t sx = xs[x], sx1 = sw > 1 ? sx + 1 : sx;
            out[x] = uint8_t((r0[sx] + r0[sx1] + r1[sx] + r1[sx1] + 2) >> 2);
        }
    }
}

void atlas_fit(const uint8_t *src, uint32_t sw, uint32_t sh, std::vector<uint8_t> *dst, uint32_t dw, uint32_t dh)
{
    dst->resize(atlas_bytes(dw, dh));
    uint8_t *d = dst->data();
    size_t dys = size_t(dw) * dh;
    memset(d, 16, dys);
    memset(d + dys, 128, dst->size() - dys);
    if (!sw || !sh) return;
    /* the largest even rect of src's aspect inside dw x dh */
    uint32_t rw = dw, rh = uint32_t(uint64_t(dw) * sh / sw);
    if (rh > dh) {
        rh = dh;
        rw = uint32_t(uint64_t(dh) * sw / sh);
    }
    rw &= ~1u;
    rh &= ~1u;
    uint32_t rx = ((dw - rw) / 2) & ~1u, ry = ((dh - rh) / 2) & ~1u;
    scale_plane(src, sw, sh, sw, d, dw, rx, ry, rw, rh);
    const uint8_t *suv = src + size_t(sw) * sh;
    uint8_t *duv = d + dys;
    /* U and V: half size, side by side in both atlases */
    scale_plane(suv, sw / 2, sh / 2, sw, duv, dw, rx / 2, ry / 2, rw / 2, rh / 2);
    scale_plane(suv + sw / 2, sw / 2, sh / 2, sw, duv + dw / 2, dw, rx / 2, ry / 2, rw / 2, rh / 2);
}

void atlas_test(std::vector<uint8_t> *dst, uint32_t w, uint32_t h, double t)
{
    /* BT.709 limited: white, yellow, cyan, green, magenta, red, blue, black */
    static const uint8_t bars[8][3] = {{235, 128, 128}, {219, 16, 138}, {188, 154, 16}, {173, 42, 26},
                                       {78, 214, 230},  {63, 102, 240}, {32, 240, 118}, {16, 128, 128}};
    dst->resize(atlas_bytes(w, h));
    uint8_t *d = dst->data();
    size_t ys = size_t(w) * h;
    uint32_t bx = uint32_t(t * (w - w / 8)) & ~1u, by = (h / 2 - h / 16) & ~1u, bw = (w / 8) & ~1u, bh = (h / 8) & ~1u;
    for (uint32_t y = 0; y < h; y++)
        for (uint32_t x = 0; x < w; x++) {
            bool box = x >= bx && x < bx + bw && y >= by && y < by + bh;
            d[size_t(y) * w + x] = box ? 235 : bars[x * 8 / w][0];
        }
    for (uint32_t y = 0; y < h / 2; y++)
        for (uint32_t x = 0; x < w / 2; x++) {
            bool box = 2 * x >= bx && 2 * x < bx + bw && 2 * y >= by && 2 * y < by + bh;
            const uint8_t *c = bars[2 * x * 8 / w];
            d[ys + size_t(y) * w + x] = box ? 128 : c[1];
            d[ys + size_t(y) * w + w / 2 + x] = box ? 128 : c[2];
        }
}

}  // namespace apd
