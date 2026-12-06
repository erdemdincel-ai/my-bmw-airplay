// SPDX-License-Identifier: GPL-3.0-or-later
/* Video from the receiver to the screens. Access units are queued from the
 * receiver's thread; one thread decodes them on the head unit's GPU (the
 * MSDK decoder of waze-on-cluster, third_party/woc), writes each picture to
 * the centre screen's video file and keeps the newest one for the HUD. */
#ifndef AIRPLAYD_PIPELINE_H
#define AIRPLAYD_PIPELINE_H

#include <stdint.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "video_out.h"

namespace apd {

class Pipeline {
public:
    struct Options {
        std::string video_path = "/dev/shm/mgu-video-mybmw_airplay";
        std::string render_node = "/dev/dri/renderD128";
        bool gpu_copy = true;
        bool decode = true;   // false: no decoder (tests); a test picture for each access unit
    };
    struct Stats {
        uint32_t w = 0, h = 0;
        double fps = 0;              // pictures out a second, over the last 2 s
        uint64_t frames = 0, dropped = 0, corrupted = 0;
        int64_t last_frame_ms = 0;   // when the newest picture came out (0: none since the stream began)
        std::string error;           // the decoder's last failure
    };

    ~Pipeline() { stop(); }
    bool start(const Options &o, std::string *err);
    void stop();
    /* One access unit (Annex-B), copied. Any thread. */
    void push(const uint8_t *data, size_t len);
    /* The stream ended: the queue is dropped and the decoder flushed; the
     * next access unit starts a new stream (at its SPS). */
    void end();
    Stats stats() const;

    /* The newest picture as a 4:2:0 atlas; false when none came since the
     * one *seq names (updated). Any thread. */
    bool latest(std::vector<uint8_t> *atlas, uint32_t *w, uint32_t *h, uint64_t *seq) const;
    /* Keep the newest picture for latest() (copying it costs; only while the
     * HUD shows it). */
    void keep_latest(bool on) { keep_ += on ? 1 : -1; }   // counted: one per display feed

    static const size_t kMaxQueue = 90;   // 3 s at 30 fps: past it, the queue is dropped

private:
    void run();
    void picture(const uint8_t *atlas, uint32_t w, uint32_t h);
    Options o_;
    std::thread th_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::deque<std::vector<uint8_t>> q_;
    bool stop_ = false, end_ = false;
    std::atomic<int> keep_{0};
    VideoOut out_;
    Stats st_;
    int64_t fps_at_ = 0;
    uint64_t fps_n_ = 0;
    std::vector<uint8_t> latest_;
    uint32_t lw_ = 0, lh_ = 0;
    uint64_t lseq_ = 0;
    std::vector<uint8_t> test_;
    uint64_t test_n_ = 0;
};

int64_t mono_ms();

}  // namespace apd

#endif
