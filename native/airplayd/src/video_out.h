// SPDX-License-Identifier: GPL-3.0-or-later
/* The centre-screen picture: I420 frames in a renderer video file
 * (idrive7-apps kit/renderd/PROTOCOL.md "Video"; the same as the app's
 * video_file.js). A 64-byte header, then nslot frames of w*h*3/2 bytes.
 * The writer fills slot (slot + 1) % nslot, then sets slot, then seq + 1.
 * A new picture size rewrites w and h in the header (the renderer reads the
 * header at each frame; PROTOCOL.md "a new size"); the file only grows. */
#ifndef AIRPLAYD_VIDEO_OUT_H
#define AIRPLAYD_VIDEO_OUT_H

#include <stddef.h>
#include <stdint.h>
#include <string>

namespace apd {

class VideoOut {
public:
    static const uint32_t kMagic = 0x4656474d;   // "MGVF"
    static const size_t kHead = 64;

    ~VideoOut() { close(false); }
    /* Opens (creates, mode 0644) path; never follows a link. */
    bool open(const std::string &path, unsigned nslot, std::string *err);
    /* One frame from a 4:2:0 atlas (Y, then U|V side by side in h/2 rows). */
    bool write_atlas(const uint8_t *atlas, uint32_t w, uint32_t h, std::string *err);
    /* One frame already in I420. */
    bool write_i420(const uint8_t *i420, uint32_t w, uint32_t h, std::string *err);
    void close(bool remove);
    uint32_t seq() const { return seq_; }
    const std::string &path() const { return path_; }

private:
    bool fit(uint32_t w, uint32_t h, std::string *err);
    uint8_t *next_slot();
    void publish();
    std::string path_;
    int fd_ = -1;
    uint8_t *map_ = nullptr;
    size_t map_len_ = 0;
    uint32_t w_ = 0, h_ = 0, nslot_ = 3, slot_ = 0, seq_ = 0;
};

}  // namespace apd

#endif
