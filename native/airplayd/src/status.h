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
    unsigned width = 0, height = 0;
    double fps = 0;
    uint64_t frames = 0, dropped = 0, corrupted = 0;
    bool selftest = false;
    std::string hud_state = "off", hud_size, hud_error;
    double hud_fps = 0;
};

std::string to_json(const Status &s, int64_t ts_ms);
/* Writes path atomically (a temporary file renamed over it), mode 0644. */
bool write_file_atomic(const std::string &path, const std::string &text);
/* The first word of a small file; empty when absent. */
std::string read_word(const std::string &path, std::string *rest = nullptr);
/* The HUD heartbeat at path is "on" and at most max_age_ms old (now_ms: epoch). */
bool hud_wanted(const std::string &path, int64_t now_ms, int64_t max_age_ms);
int64_t epoch_ms();
/* The runtime folder: made if missing, 0775, group `group` when it exists,
 * so the app (in that group) can write its requests. */
bool prepare_run_dir(const std::string &dir, const std::string &group, std::string *err);

}  // namespace apd

#endif
