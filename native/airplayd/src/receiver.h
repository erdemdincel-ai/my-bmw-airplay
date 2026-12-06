// SPDX-License-Identifier: GPL-3.0-or-later
/* The AirPlay receiver: UxPlay's library (third_party/uxplay/lib, GPL-3.0)
 * set up as uxplay.cpp does (start_dnssd, start_raop_server,
 * register_dnssd), mirroring only: H.264 (no H.265 bit), no HLS, no PIN,
 * legacy pairing, 1920x1080 at 30 fps advertised. Audio is accepted and
 * dropped (the head unit's audio path is not ours to take).
 * Its video (Annex-B access units, one per callback) goes to on_video, from
 * the library's mirroring thread. */
#ifndef AIRPLAYD_RECEIVER_H
#define AIRPLAYD_RECEIVER_H

#include <stdint.h>
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "netif.h"

struct raop_s;
struct dnssd_s;

namespace apd {

class Receiver {
public:
    struct Options {
        std::string name = "My Bmw AirPlay";
        std::vector<char> hw_addr;     // 6 bytes
        uint32_t mdns_addr = 0;        // IPv4 (network order) mDNS answers with and joins on
        std::string mdns_ips;          // or several, "a.b.c.d,e.f.g.h": answers on each
        std::string keyfile;           // the receiver's key (empty: a new one each start)
        unsigned width = 1920, height = 1080, fps = 30;
        Ports ports;                   // netif.h pick_ports()
    };
    /* data: Annex-B bytes of one access unit; valid during the call. */
    std::function<void(const uint8_t *data, size_t len)> on_video;
    /* The mirroring stream ended (the phone stopped, or the connection went). */
    std::function<void()> on_video_end;

    ~Receiver() { stop(); }
    /* err: a short reason the app translates; detail(): what exactly failed */
    bool start(const Options &o, std::string *err);
    std::string detail() const { return detail_; }
    /* mDNS questions seen and answered per interface since start (lib/mdnsd patch) */
    static std::string mdns_stats();
    void stop();
    bool running() const { return raop_ != nullptr; }

    /* Called once a second: counts the seconds without the phone's
     * feedback while a client is connected. True when the connection is to
     * be dropped (no feedback for kFeedbackLimit s, or the library asked
     * for a reset): stop() and start() again. */
    bool tick();
    static const int kFeedbackLimit = 15;

    int connections() const { return conns_.load(); }
    bool mirroring() const { return mirroring_.load(); }
    std::string device() const;
    std::string model() const;

    /* the library's callbacks, as C functions with cls = this */
    void cb_conn_init() { conns_++; }
    void cb_conn_destroy();
    void cb_conn_reset(int reason);
    void cb_feedback() { missed_ = 0; }
    void cb_client(const char *deviceid, const char *model, const char *name);
    void cb_video(const uint8_t *data, int len);
    void cb_video_end();
    void cb_mirroring(bool on) { mirroring_ = on; if (!on) cb_video_end(); }

private:
    struct raop_s *raop_ = nullptr;
    struct dnssd_s *dnssd_ = nullptr;
    std::atomic<int> conns_{0};
    std::atomic<int> missed_{0};
    std::atomic<bool> reset_{false}, mirroring_{false};
    mutable std::mutex mu_;
    std::string device_, model_, detail_;
};

}  // namespace apd

#endif
