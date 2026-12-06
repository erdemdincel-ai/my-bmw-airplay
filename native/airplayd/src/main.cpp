// SPDX-License-Identifier: GPL-3.0-or-later
/* airplayd - the AirPlay screen-mirroring receiver of My Bmw AirPlay, for
 * BMW iDrive 7 head units (MGU). See ../README.md.
 *
 *   airplayd [--run-dir /run/mybmw-airplay] [--video /dev/shm/mgu-video-mybmw_airplay]
 *            [--name "My Bmw AirPlay"] [--iface wlan_bridge] [--group tm_oap_app]
 *            [--selftest-clip FILE (default: the clip in the program)] [--cr-socket PATH] [--keyfile PATH]
 *            [--no-firewall] [--no-decode] [--start] [-v]
 *
 * It waits for the app's requests (control file) and tells the app what it
 * does (status.json). Started ("start"): the receiver advertises itself on
 * the car's Wi-Fi (mDNS), takes the iPhone's mirroring stream, decodes it on
 * the GPU and writes each picture to the centre screen's video file; while
 * the app's HUD heartbeat says on, the picture goes to the head-up display
 * too. "selftest" plays the bundled clip through the same decoder and
 * screens, without an iPhone or a network. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <atomic>
#include <deque>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "cluster_render/protocol.h"
#include "hud_feed.h"
#include "log.h"
#include "nal_reader.h"
#include "netif.h"
#include "pipeline.h"
#include "receiver.h"
#include "status.h"

#ifndef APD_VERSION
#define APD_VERSION "dev"
#endif

extern "C" const uint8_t apd_selftest_clip[], apd_selftest_clip_end[];

namespace {

std::atomic<bool> g_quit{false};
void on_signal(int) { g_quit = true; }

struct Args {
    std::string run_dir = "/run/mybmw-airplay";
    std::string video = "/dev/shm/mgu-video-mybmw_airplay";
    std::string name = "My Bmw AirPlay";
    std::string iface, group = "tm_oap_app", clip, cr_socket, keyfile;
    bool firewall = true, decode = true, start = false;
};

bool parse(int argc, char **argv, Args *a)
{
    for (int i = 1; i < argc; i++) {
        std::string k = argv[i];
        auto val = [&](std::string *out) {
            if (i + 1 >= argc) return false;
            *out = argv[++i];
            return true;
        };
        bool ok = true;
        if (k == "--run-dir") ok = val(&a->run_dir);
        else if (k == "--video") ok = val(&a->video);
        else if (k == "--name") ok = val(&a->name);
        else if (k == "--iface") ok = val(&a->iface);
        else if (k == "--group") ok = val(&a->group);
        else if (k == "--selftest-clip") ok = val(&a->clip);
        else if (k == "--cr-socket") ok = val(&a->cr_socket);
        else if (k == "--keyfile") ok = val(&a->keyfile);
        else if (k == "--no-firewall") a->firewall = false;
        else if (k == "--no-decode") a->decode = false;
        else if (k == "--start") a->start = true;
        else if (k == "-v") cld::log_verbose = 1;
        else if (k == "--version") {
            printf("airplayd %s\n", APD_VERSION);
            exit(0);
        } else {
            fprintf(stderr, "airplayd: unknown option %s\n", k.c_str());
            return false;
        }
        if (!ok) {
            fprintf(stderr, "airplayd: %s needs a value\n", k.c_str());
            return false;
        }
    }
    return true;
}

/* The self-test: the clip's access units into the pipeline at 30 a second,
 * over and over, until stopped. */
class SelfTest {
public:
    ~SelfTest() { stop(); }
    bool start(const std::string &path, apd::Pipeline *p, std::string *err)
    {
        stop();
        std::vector<uint8_t> bytes;
        if (path.empty()) {
            bytes.assign(apd_selftest_clip, apd_selftest_clip_end);
        } else {
            std::ifstream f(path, std::ios::binary);
            bytes.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
        }
        if (bytes.empty()) {
            *err = "self-test clip missing";
            return false;
        }
        aus_.clear();
        woc::NalReader r;
        auto sink = [this](const woc::AccessUnit &au) { aus_.emplace_back(au.data, au.data + au.size); };
        r.push(bytes.data(), bytes.size(), false, sink);
        r.flush(sink);
        if (aus_.empty()) {
            *err = "self-test clip unreadable";
            return false;
        }
        stop_ = false;
        th_ = std::thread([this, p] {
            int64_t next = apd::mono_ms();
            size_t i = 0;
            while (!stop_) {
                p->push(aus_[i].data(), aus_[i].size());
                i = (i + 1) % aus_.size();
                next += 33;
                int64_t wait = next - apd::mono_ms();
                if (wait > 0) usleep((useconds_t)wait * 1000);
                else next = apd::mono_ms();
            }
        });
        cld::log('I', "selftest: %zu access units from %s", aus_.size(), path.empty() ? "the program" : path.c_str());
        return true;
    }
    void stop()
    {
        stop_ = true;
        if (th_.joinable()) th_.join();
    }
    bool running() const { return th_.joinable(); }

private:
    std::vector<std::vector<uint8_t>> aus_;
    std::thread th_;
    std::atomic<bool> stop_{false};
};

}  // namespace

int main(int argc, char **argv)
{
    Args a;
    if (!parse(argc, argv, &a)) return 2;
    cld::log_name = "airplayd";
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGPIPE, SIG_IGN);
    cld::log('I', "airplayd %s", APD_VERSION);

    std::string err;
    if (!apd::prepare_run_dir(a.run_dir, a.group, &err)) {
        cld::log('E', "%s", err.c_str());
        return 1;
    }
    const std::string status_path = a.run_dir + "/status.json", control = a.run_dir + "/control",
                      hud_path = a.run_dir + "/hud", cluster_path = a.run_dir + "/cluster";

    apd::Pipeline pipe;
    apd::Receiver rx;
    SelfTest selftest;
    apd::HudFeed hud(&pipe, a.cr_socket.empty() ? cr::kDefaultSocket : a.cr_socket);
    /* the instrument cluster: the map area under the gauges (cluster-render "map") */
    apd::HudFeed cluster(&pipe, a.cr_socket.empty() ? cr::kDefaultSocket : a.cr_socket, "map");
    rx.on_video = [&pipe](const uint8_t *d, size_t n) { pipe.push(d, n); };
    rx.on_video_end = [&pipe] { pipe.end(); };
    hud.start();
    cluster.start();

    apd::Status st;
    st.name = a.name;
    st.version = APD_VERSION;
    std::string want = a.start ? "start" : "stop", mode = "stop", last_json;
    int64_t next_tick = 0, next_fw = 0, retry_at = 0, next_net = 0;
    apd::NetIf cur;
    apd::Ports cur_ports;
    std::string last_ifs = "-", net_seen;
    int64_t net_since = 0;

    auto stop_all = [&] {
        selftest.stop();
        rx.stop();
        pipe.stop();
        hud.want(false);
        cluster.want(false);
        mode = "stop";
    };

    uint64_t log_seq = 0;
    std::deque<std::string> log_tail;
    while (!g_quit) {
        int64_t now = apd::mono_ms();
        {
            std::vector<std::string> lines;
            cld::log_lines_since(&log_seq, &lines);
            for (std::string &l : lines) {
                while (!l.empty() && (l.back() == '\n' || l.back() == '\r')) l.pop_back();
                log_tail.push_back(l);
            }
            while (log_tail.size() > 14) log_tail.pop_front();
            st.log.assign(log_tail.begin(), log_tail.end());
        }
        std::string w = apd::read_word(control);
        if (w == "start" || w == "stop" || w == "selftest") want = w;

        bool tick = now >= next_tick;
        if (tick) next_tick = now + 1000;

        /* where to advertise: checked every second */
        std::vector<apd::NetIf> ifs;
        if (tick) {
            ifs = apd::list_ifs();
            st.interfaces.clear();
            std::string all;
            for (const apd::NetIf &n : ifs) {
                st.interfaces.push_back(n.name + " " + n.ip + (n.up ? "" : " (down)"));
                all += (all.empty() ? "" : ", ") + st.interfaces.back();
            }
            if (all != last_ifs) cld::log('I', "interfaces: %s", all.empty() ? "none" : all.c_str());
            last_ifs = all;
            st.shm = apd::shm_videos();
            if (now >= next_net) {
                /* the car's hotspot and who is on it: is the iPhone on the car's Wi-Fi? */
                std::vector<std::string> hs = apd::hotspot_info();
                std::string all_if;
                for (const apd::NetIf &n : ifs) all_if += (all_if.empty() ? "" : ",") + n.name;
                st.clients = apd::net_clients(all_if);
                if (hs != st.hotspot)
                    for (const std::string &h : hs) {
                        /* the passphrase stays out of the log */
                        size_t p = h.find(" pass ");
                        cld::log('I', "hotspot: %s", (p == std::string::npos ? h : h.substr(0, p)).c_str());
                    }
                st.hotspot = hs;
                if (st.audio.empty()) {
                    st.audio = apd::audio_info();
                    for (const std::string &x : st.audio) cld::log('I', "audio: %s", x.c_str());
                }
                next_net = now + 5000;
            }
        }

        if (want != mode) {
            stop_all();
            st.error.clear();
            st.detail.clear();
            st.mdns.clear();
            if (want == "start" || want == "selftest") {
                st.state = "starting";
                retry_at = 0;
            } else {
                st.state = "stopped";
                if (a.firewall) apd::firewall_close();
                st.firewall.clear();
            }
            mode = want == "stop" ? "stop" : "pending-" + want;
        }

        if (mode == "pending-selftest" && now >= retry_at) {
            apd::Pipeline::Options po;
            po.video_path = a.video;
            po.decode = a.decode;
            if (pipe.start(po, &err) && selftest.start(a.clip, &pipe, &err)) {
                mode = "selftest";
                st.error.clear();
            } else {
                pipe.stop();
                st.state = "error";
                st.error = err;
                retry_at = now + 5000;
            }
        }

        if (mode == "pending-start" && now >= retry_at && tick) {
            apd::NetIf n = apd::pick_ifs(ifs, a.iface);
            if (n.name.empty()) {
                st.state = "error";
                st.error = "no Wi-Fi network";
                st.iface.clear();
                st.ip.clear();
                retry_at = now + 3000;
            } else {
                apd::Receiver::Options ro;
                std::vector<std::string> busy;
                bool ports_ok = apd::pick_ports(&ro.ports, &busy);
                st.busy = busy;
                if (!busy.empty() && st.ports != ro.ports.text())
                    for (const std::string &b : busy) cld::log('W', "port in use: %s", b.c_str());
                st.ports = ro.ports.text();
                ro.name = a.name;
                ro.hw_addr = apd::mac_of(apd::split_list(n.name)[0]);
                ro.mdns_addr = n.addr;
                ro.mdns_ips = n.ip;
                ro.keyfile = a.keyfile;
                apd::Pipeline::Options po;
                po.video_path = a.video;
                po.decode = a.decode;
                if (!ports_ok) {
                    err = "AirPlay port in use";
                    st.detail = "no free block of ports";
                    st.state = "error";
                    st.error = err;
                    retry_at = now + 5000;
                } else if (pipe.start(po, &err) && rx.start(ro, &err)) {
                    mode = "start";
                    cur = n;
                    cur_ports = ro.ports;
                    st.iface = n.name;
                    st.ip = n.ip;
                    st.error.clear();
                    st.detail.clear();
                    next_fw = 0;
                    cld::log('I', "receiver on %s (%s)", n.name.c_str(), n.ip.c_str());
                } else {
                    st.detail = rx.detail();
                    rx.stop();
                    pipe.stop();
                    st.state = "error";
                    st.error = err;
                    retry_at = now + 5000;
                }
            }
        }

        if (mode == "start" && tick) {
            st.mdns = apd::Receiver::mdns_stats();
            bool restart = rx.tick();
            apd::NetIf n = apd::pick_ifs(ifs, a.iface);
            /* A change of networks restarts the receiver (mDNS and the firewall
             * rules follow the new set), but only once it has held a while: an
             * interface that comes and goes (the CarPlay Wi-Fi Direct group, a
             * home Wi-Fi at the edge of its range) must not keep the receiver
             * restarting, which hides it from the iPhone. The first network
             * gone: 3 s; another one: 15 s, and never while an iPhone is on. */
            bool changed = n.name != cur.name || n.ip != cur.ip;
            bool same_first = !n.name.empty() && n.addr == cur.addr &&
                              apd::split_list(n.name)[0] == apd::split_list(cur.name)[0];
            if (!changed || n.name + "|" + n.ip != net_seen) {
                net_seen = changed ? n.name + "|" + n.ip : "";
                net_since = now;
            }
            int64_t hold = same_first ? 15000 : 3000;
            bool busy = rx.mirroring() || !rx.device().empty();
            if (changed && now - net_since >= hold && !(same_first && busy)) {
                cld::log('I', "network changed (%s %s -> %s %s): restarting", cur.name.c_str(), cur.ip.c_str(),
                         n.name.c_str(), n.ip.c_str());
                restart = true;
            }
            if (restart) {
                stop_all();
                mode = "pending-start";
                st.state = "starting";
                retry_at = now + 1000;
            } else if (a.firewall && now >= next_fw) {
                std::string fw = apd::firewall_ensure(cur.name, cur_ports);
                if (fw != "kept") cld::log(fw.compare(0, 5, "error") ? 'I' : 'W', "firewall: %s", fw.c_str());
                st.firewall = fw == "kept" ? st.firewall : fw;
                next_fw = now + 30000;
            }
        }

        /* the state the app shows */
        apd::Pipeline::Stats ps = pipe.stats();
        /* A mirroring phone sends pictures only when its screen changes:
         * while its stream lasts, the last picture is the screen. */
        bool fresh = ps.last_frame_ms != 0 &&
                     (mode == "start" ? rx.mirroring() : now - ps.last_frame_ms < 3000);
        if (mode == "start") {
            st.device = rx.device();
            st.model = rx.model();
            if (fresh) st.state = "streaming";
            else if (rx.mirroring() || !st.device.empty()) st.state = "connected";
            else st.state = "waiting";
        } else if (mode == "selftest") {
            st.device = "self-test";
            st.state = fresh ? "streaming" : "connected";
        } else {
            st.device.clear();
            st.model.clear();
        }
        st.selftest = mode == "selftest";
        st.video = mode == "start" || mode == "selftest" ? a.video : "";
        st.width = fresh ? ps.w : 0;
        st.height = fresh ? ps.h : 0;
        st.fps = fresh ? ps.fps : 0;
        st.frames = ps.frames;
        st.dropped = ps.dropped;
        st.corrupted = ps.corrupted;
        if ((mode == "start" || mode == "selftest") && !ps.error.empty() && !fresh) st.error = ps.error;
        else if (mode == "start" || mode == "selftest") st.error.clear();

        /* the HUD: only on the app's fresh heartbeat, and only with a picture */
        bool hud_on = fresh && apd::hud_wanted(hud_path, apd::epoch_ms(), apd::HudFeed::kHeartbeatMs);
        int64_t now_epoch = apd::epoch_ms();
        bool cl_on = fresh && apd::hud_wanted(cluster_path, now_epoch, apd::HudFeed::kHeartbeatMs);
        if (tick) {
            /* the driver's framing, from the app's settings */
            apd::View v;
            apd::heartbeat_view(hud_path, &v);
            hud.view(v);
            apd::heartbeat_view(cluster_path, &v);
            cluster.view(v);
        }
        cluster.want(cl_on);
        apd::HudFeed::Info ci = cluster.info();
        st.cl_state = ci.state;
        st.cl_size = ci.size;
        st.cl_fps = ci.fps;
        st.cl_error = ci.error;
        hud.want(hud_on);
        apd::HudFeed::Info hi = hud.info();
        st.hud_state = hi.state;
        st.hud_size = hi.size;
        st.hud_fps = hi.fps;
        st.hud_error = hi.error;

        /* written at each change of what the app shows, and every second
         * (the counters and rates ride along) */
        apd::Status key = st;
        key.frames = key.dropped = key.corrupted = 0;
        key.fps = key.hud_fps = key.cl_fps = 0;
        key.log.clear();
        key.shm.clear();
        std::string json = apd::to_json(key, 0);
        if (json != last_json || tick) {
            apd::write_file_atomic(status_path, apd::to_json(st, apd::epoch_ms()));
            if (json != last_json && st.state != "streaming")
                cld::log('I', "state %s%s%s", st.state.c_str(), st.error.empty() ? "" : " - ", st.error.c_str());
            last_json = json;
        }
        usleep(100 * 1000);
    }

    cld::log('I', "stopping");
    hud.want(false);
    cluster.want(false);
    cluster.stop();
    hud.stop();
    stop_all();
    if (a.firewall) apd::firewall_close();
    st = apd::Status();
    st.name = a.name;
    st.version = APD_VERSION;
    apd::write_file_atomic(status_path, apd::to_json(st, apd::epoch_ms()));
    return 0;
}
