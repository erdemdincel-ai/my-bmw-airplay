// SPDX-License-Identifier: GPL-3.0-or-later
/* The picture on the head-up display, through the shared cluster renderer
 * (idrive-apps cluster-render, its "hud" target: 800x480, or 480x240 on
 * some cars). The client exists only while the HUD is wanted: the moment it
 * is not (the app's heartbeat says off or stops, or the stream ends), the
 * client goes and with it the layer, at once.
 * The safety gate is the app's (drive_gate.js: parked, in P, speed signal
 * alive); this side only obeys its heartbeat, and drops the HUD after
 * kHeartbeatMs without one. */
#ifndef AIRPLAYD_HUD_FEED_H
#define AIRPLAYD_HUD_FEED_H

#include <stdint.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include "atlas_ops.h"

namespace apd {

class Pipeline;

class HudFeed {
public:
    struct Info {
        std::string state = "off";   // off | starting | on | unavailable
        std::string size, error;
        double fps = 0;
    };
    static const int kHeartbeatMs = 1500;
    static const unsigned kMaxFps = 12;   // the HUD's share of the cluster upload

    /* target: cluster-render's "hud", or "map" (the instrument cluster's
     * centre, 1088x480 on iDrive 7) or "panel" (the whole cluster). */
    HudFeed(Pipeline *p, const std::string &socket_path, const std::string &target = "hud")
        : p_(p), socket_(socket_path), target_(target) {}
    ~HudFeed() { stop(); }
    void start();
    void stop();
    void want(bool on) { want_ = on; }
    void view(const View &v)
    {
        std::lock_guard<std::mutex> l(mu_);
        view_ = v;
    }
    Info info() const;

private:
    void run();
    void set(const std::string &state, const std::string &err);
    Pipeline *p_;
    std::string socket_, target_;
    View view_;
    std::thread th_;
    std::atomic<bool> stop_{false}, want_{false};
    mutable std::mutex mu_;
    Info info_;
};

/* "hud:800x480" in a hello's targets ("map:1088x480,panel:1920x720,..."). */
bool parse_target(const std::string &targets, const std::string &name, unsigned *w, unsigned *h);

}  // namespace apd

#endif
