// SPDX-License-Identifier: GPL-3.0-or-later
/* The link with the app (apps/mybmw_airplay/status.js), in the tool's
 * runtime folder (/run/mybmw-airplay, group tm_oap_app, 0775):
 *   status.json  written here, atomically, at each change and every second
 *   control      the app's request: "start", "stop" or "selftest"
 *   hud          the app's HUD heartbeat: "on <ms>" or "off <ms>" (epoch ms),
 *                rewritten every 0.5 s while the car is parked */
#ifndef AIRPLAYD_STATUS_H
#define AIRPLAYD_STATUS_H

#include <stdint.h>
#include <string>
#include <vector>

namespace apd {

struct Status {
    std::string state = "stopped";   // stopped|starting|waiting|connected|streaming|error
    std::string name, device, model, video, error, iface, ip, firewall, version;
    std::vector<std::string> interfaces;   // "wlan_bridge 192.168.1.1", ...
    std::string detail, ports;             // what exactly failed; the ports in use ("tcp 7000,7100 udp ...")
    std::vector<std::string> busy;         // other programs on AirPlay's ports ("tcp 7000 carplay[812]")
    std::vector<std::string> log;          // the newest log lines, for the app's diagnostics
    std::vector<std::string> shm;
    std::vector<std::string> hotspot;      // the car's access points (netif.h hotspot_info)
    std::vector<std::string> audio;        // netif.h audio_info
    std::string mdns;                      // mDNS questions seen and answered per interface
    std::vector<std::string> clients;      // devices seen on the Wi-Fi networks ("wlan_bridge 172.16.222.10")          // /dev/shm/mgu-video-* as this service sees them
    unsigned width = 0, height = 0;
    double fps = 0;
    uint64_t frames = 0, dropped = 0, corrupted = 0;
    bool selftest = false;
    std::string hud_state = "off", hud_size, hud_error;
    double hud_fps = 0;
    std::string cl_state = "off", cl_size, cl_error;   // the instrument cluster (cluster-render "map")
    double cl_fps = 0;
};

std::string to_json(const Status &s, int64_t ts_ms);
/* Writes path atomically (a temporary file renamed over it), mode 0644. */
bool write_file_atomic(const std::string &path, const std::string &text);
/* The first word of a small file; empty when absent. */
std::string read_word(const std::string &path, std::string *rest = nullptr);
/* The HUD heartbeat at path is "on" and at most max_age_ms old (now_ms: epoch). */
bool hud_wanted(const std::string &path, int64_t now_ms, int64_t max_age_ms);
/* The framing the app asks for in the same file: "on <ms> zoom=120 dx=0 dy=-10";
 * absent words keep their defaults (100, 0, 0). */
struct View;
void heartbeat_view(const std::string &path, View *v);
int64_t epoch_ms();
/* Every /dev/shm/mgu-video-* file: "name WxH seq N uid U" (or what is wrong
 * with it), as a root service sees /dev/shm: an app's own file missing here
 * means the app writes to a /dev/shm of its own, which the renderer cannot
 * see either. */
std::vector<std::string> shm_videos(const std::string &dir = "/dev/shm");
/* The runtime folder: made if missing, 0775, group `group` when it exists,
 * so the app (in that group) can write its requests. */
bool prepare_run_dir(const std::string &dir, const std::string &group, std::string *err);

}  // namespace apd

#endif
