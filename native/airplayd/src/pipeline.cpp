// SPDX-License-Identifier: GPL-3.0-or-later
#include "pipeline.h"

#include <time.h>

#include "decoder_msdk.h"
#include "atlas_ops.h"
#include "log.h"

namespace apd {

int64_t mono_ms()
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

bool Pipeline::start(const Options &o, std::string *err)
{
    stop();
    o_ = o;
    if (!out_.open(o.video_path, 3, err)) return false;
    {
        std::lock_guard<std::mutex> l(mu_);
        stop_ = false;
        end_ = false;
        q_.clear();
        st_ = Stats();
    }
    fps_at_ = mono_ms();
    fps_n_ = 0;
    th_ = std::thread(&Pipeline::run, this);
    return true;
}

void Pipeline::stop()
{
    {
        std::lock_guard<std::mutex> l(mu_);
        stop_ = true;
    }
    cv_.notify_all();
    if (th_.joinable()) th_.join();
    out_.close(true);
}

void Pipeline::push(const uint8_t *data, size_t len)
{
    std::lock_guard<std::mutex> l(mu_);
    if (stop_) return;
    if (q_.size() >= kMaxQueue) {
        /* the decoder is behind by seconds: start again at the next SPS
         * (the phone sends one with each key frame) */
        st_.dropped += q_.size();
        q_.clear();
        end_ = true;
        cld::log('W', "pipeline: decoder %zu access units behind, queue dropped", kMaxQueue);
    }
    q_.emplace_back(data, data + len);
    cv_.notify_one();
}

void Pipeline::end()
{
    std::lock_guard<std::mutex> l(mu_);
    q_.clear();
    end_ = true;
    st_.last_frame_ms = 0;   // no picture until the next stream's first
    cv_.notify_one();
}

Pipeline::Stats Pipeline::stats() const
{
    std::lock_guard<std::mutex> l(mu_);
    return st_;
}

bool Pipeline::latest(std::vector<uint8_t> *atlas, uint32_t *w, uint32_t *h, uint64_t *seq) const
{
    std::lock_guard<std::mutex> l(mu_);
    if (!lseq_ || lseq_ == *seq) return false;
    *atlas = latest_;
    *w = lw_;
    *h = lh_;
    *seq = lseq_;
    return true;
}

void Pipeline::picture(const uint8_t *atlas, uint32_t w, uint32_t h)
{
    std::string err;
    if (!out_.write_atlas(atlas, w, h, &err)) {
        std::lock_guard<std::mutex> l(mu_);
        if (st_.error != err) cld::log('E', "pipeline: %s", err.c_str());
        st_.error = err;
        return;
    }
    int64_t now = mono_ms();
    std::lock_guard<std::mutex> l(mu_);
    if (st_.w != w || st_.h != h) cld::log('I', "pipeline: picture %ux%u", w, h);
    st_.w = w;
    st_.h = h;
    st_.frames++;
    st_.last_frame_ms = now;
    fps_n_++;
    if (now - fps_at_ >= 2000) {
        st_.fps = double(fps_n_) * 1000.0 / double(now - fps_at_);
        fps_n_ = 0;
        fps_at_ = now;
    }
    if (keep_.load() > 0) {
        latest_.assign(atlas, atlas + size_t(w) * (h + h / 2));
        lw_ = w;
        lh_ = h;
        lseq_++;
    }
}

void Pipeline::run()
{
    woc::Decoder dec;
    bool ready = false;
    int64_t retry_at = 0;
    auto sink = [this](const woc::VideoFrame &f) {
        if (f.corrupted) {
            std::lock_guard<std::mutex> l(mu_);
            st_.corrupted++;
        }
        if (f.atlas) picture(f.atlas->data(), f.w, f.h);
        else if (f.same) {
            /* the picture again: the file keeps it; count it as shown */
            std::lock_guard<std::mutex> l(mu_);
            st_.last_frame_ms = mono_ms();
            fps_n_++;
        }
    };
    for (;;) {
        std::vector<uint8_t> au;
        bool ended = false;
        {
            std::unique_lock<std::mutex> l(mu_);
            cv_.wait(l, [this] { return stop_ || end_ || !q_.empty(); });
            if (stop_) break;
            if (end_) {
                end_ = false;
                ended = true;
            } else {
                au.swap(q_.front());
                q_.pop_front();
            }
        }
        if (ended) {
            if (ready) dec.flush(sink);
            continue;
        }
        if (!o_.decode) {
            /* no decoder (tests): each access unit becomes a test picture,
             * so the screens' side runs as it would */
            atlas_test(&test_, 1280, 720, double(test_n_++ % 60) / 60.0);
            picture(test_.data(), 1280, 720);
            continue;
        }
        if (!ready) {
            if (mono_ms() < retry_at) continue;
            std::string err;
            /* out 0x0: the stream's own size (the phone's, up to the
             * 1920x1080 advertised); exact levels */
            if (!dec.init(o_.render_node.c_str(), 0, 0, 0, o_.gpu_copy, &err)) {
                cld::log('E', "pipeline: decoder init: %s", err.c_str());
                std::lock_guard<std::mutex> l(mu_);
                st_.error = "video decoder failed";
                retry_at = mono_ms() + 5000;
                continue;
            }
            ready = true;
            std::lock_guard<std::mutex> l(mu_);
            st_.error.clear();
        }
        std::string err;
        if (!dec.feed(au.data(), au.size(), sink, &err, true, true)) {
            std::lock_guard<std::mutex> l(mu_);
            if (st_.error != err) cld::log('W', "pipeline: decode: %s", err.c_str());
            st_.error = err;
        }
    }
    if (ready) dec.shutdown();
}

}  // namespace apd
