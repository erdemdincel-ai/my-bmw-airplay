// SPDX-License-Identifier: GPL-3.0-or-later
#include "hud_feed.h"

#include <poll.h>
#include <stdio.h>
#include <unistd.h>

#include <memory>
#include <vector>

#include "atlas_ops.h"
#include "cluster_render/client.h"
#include "log.h"
#include "pipeline.h"

namespace apd {

bool parse_target(const std::string &targets, const std::string &name, unsigned *w, unsigned *h)
{
    size_t pos = 0;
    while (pos <= targets.size()) {
        size_t end = targets.find(',', pos);
        if (end == std::string::npos) end = targets.size();
        std::string t = targets.substr(pos, end - pos);
        unsigned a = 0, b = 0;
        if (t.compare(0, name.size() + 1, name + ":") == 0 &&
            sscanf(t.c_str() + name.size() + 1, "%ux%u", &a, &b) == 2 && a >= 16 && b >= 16) {
            *w = a & ~1u;
            *h = b & ~1u;
            return true;
        }
        pos = end + 1;
    }
    return false;
}

void HudFeed::start()
{
    stop();
    stop_ = false;
    th_ = std::thread(&HudFeed::run, this);
}

void HudFeed::stop()
{
    stop_ = true;
    if (th_.joinable()) th_.join();
}

HudFeed::Info HudFeed::info() const
{
    std::lock_guard<std::mutex> l(mu_);
    return info_;
}

void HudFeed::set(const std::string &state, const std::string &err)
{
    std::lock_guard<std::mutex> l(mu_);
    if (info_.state != state || info_.error != err)
        cld::log('I', "%s: %s%s%s", target_.c_str(), state.c_str(), err.empty() ? "" : " - ", err.c_str());
    info_.state = state;
    info_.error = err;
    if (state != "on") info_.fps = 0;
}

void HudFeed::run()
{
    std::unique_ptr<cr::Client> c;
    uint32_t ref = 0;
    unsigned tw = 0, th = 0;
    std::string refused;
    std::vector<uint8_t> src, out;
    uint32_t sw = 0, sh = 0;
    uint64_t seq = 0, id = 0, sent = 0;
    int64_t last_send = 0, fps_at = mono_ms(), started = 0;
    while (!stop_) {
        int64_t now = mono_ms();
        if (!want_) {
            if (c) {
                c.reset();   // the socket goes, and the service drops our layer
                ref = 0;
                p_->keep_latest(false);
                set("off", "");
            }
            usleep(50 * 1000);
            continue;
        }
        if (!c) {
            c.reset(new cr::Client(target_ == "hud" ? "mybmw-airplay" : "mybmw-airplay-" + target_, socket_));
            std::string tg = target_;
            c->on_layer = [&refused, tg](uint32_t, const std::string &state, const std::string &why) {
                cld::log('I', "%s: layer %s%s%s", tg.c_str(), state.c_str(), why.empty() ? "" : " - ", why.c_str());
                if (state == "refused" || state == "error") refused = why.empty() ? state : why;
            };
            c->on_error = [tg](const std::string &op, uint32_t r, const std::string &why) {
                cld::log('W', "%s: %s %u: %s", tg.c_str(), op.c_str(), r, why.c_str());
            };
            ref = 0;
            refused.clear();
            seq = 0;
            started = now;
            p_->keep_latest(true);
            set("starting", "");
        }
        struct pollfd pfd = {c->fd(), (short)(c->wants_write() ? POLLIN | POLLOUT : POLLIN), 0};
        if (pfd.fd >= 0) poll(&pfd, 1, 20);
        else usleep(20 * 1000);
        now = mono_ms();
        c->poll(now);
        if (!c->connected()) {
            if (now - started > 5000) set("unavailable", "cluster-render not running");
            continue;
        }
        if (!ref) {
            if (!parse_target(c->targets, target_, &tw, &th)) {
                set("unavailable", target_ == "hud" ? "no HUD on this car" : "no such cluster target");
                continue;
            }
            cr::LayerOptions lo;
            lo.target = target_;
            lo.klass = "content";
            cr::VideoOptions vo;
            vo.w = tw;
            vo.h = th;
            vo.fps = kMaxFps;
            ref = c->video(lo, vo);
            char sz[32];
            snprintf(sz, sizeof sz, "%ux%u", tw, th);
            std::lock_guard<std::mutex> l(mu_);
            info_.size = sz;
        }
        if (!refused.empty()) {
            set("unavailable", refused);
            continue;
        }
        if (now - last_send < int64_t(1000 / kMaxFps)) continue;
        if (!p_->latest(&src, &sw, &sh, &seq)) continue;
        View v;
        {
            std::lock_guard<std::mutex> l(mu_);
            v = view_;
        }
        atlas_fit_view(src.data(), sw, sh, &out, tw, th, v);
        atlas_dim(&out, tw, th, v.bright);
        if (out.size() != c->frame_bytes(ref)) continue;
        if (c->frame(ref, &out, ++id)) {
            sent++;
            last_send = now;
            set("on", "");
        }
        if (now - fps_at >= 2000) {
            std::lock_guard<std::mutex> l(mu_);
            info_.fps = double(sent) * 1000.0 / double(now - fps_at);
            sent = 0;
            fps_at = now;
        }
    }
    p_->keep_latest(false);
}

}  // namespace apd
