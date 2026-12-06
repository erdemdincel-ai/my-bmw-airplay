// SPDX-License-Identifier: GPL-3.0-or-later
#include "status.h"
#include "atlas_ops.h"

#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <grp.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <stdlib.h>
#include <unistd.h>

#include <algorithm>
#include <sstream>

namespace apd {

static std::string q(const std::string &s)
{
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') {
            o += '\\';
            o += (char)c;
        } else if (c < 0x20) {
            char b[8];
            snprintf(b, sizeof b, "\\u%04x", c);
            o += b;
        } else {
            o += (char)c;
        }
    }
    return o + "\"";
}

static std::string num(double v)
{
    char b[32];
    snprintf(b, sizeof b, "%.1f", v);
    return b;
}

std::string to_json(const Status &s, int64_t ts)
{
    std::ostringstream o;
    o << "{\"state\":" << q(s.state) << ",\"name\":" << q(s.name);
    if (!s.device.empty()) o << ",\"device\":" << q(s.device);
    if (!s.model.empty()) o << ",\"model\":" << q(s.model);
    if (s.width) o << ",\"width\":" << s.width << ",\"height\":" << s.height << ",\"fps\":" << num(s.fps);
    if (!s.video.empty()) o << ",\"video\":" << q(s.video);
    if (!s.error.empty()) o << ",\"error\":" << q(s.error);
    o << ",\"frames\":" << s.frames << ",\"dropped\":" << s.dropped << ",\"corrupted\":" << s.corrupted;
    if (s.selftest) o << ",\"selftest\":true";
    o << ",\"iface\":" << q(s.iface) << ",\"ip\":" << q(s.ip) << ",\"firewall\":" << q(s.firewall);
    o << ",\"interfaces\":[";
    for (size_t i = 0; i < s.interfaces.size(); i++) o << (i ? "," : "") << q(s.interfaces[i]);
    o << "]";
    if (!s.detail.empty()) o << ",\"detail\":" << q(s.detail);
    if (!s.ports.empty()) o << ",\"ports\":" << q(s.ports);
    o << ",\"busy\":[";
    for (size_t i = 0; i < s.busy.size(); i++) o << (i ? "," : "") << q(s.busy[i]);
    o << "],\"log\":[";
    for (size_t i = 0; i < s.log.size(); i++) o << (i ? "," : "") << q(s.log[i]);
    if (!s.mdns.empty()) o << "],\"mdns\":" << q(s.mdns) << ",\"hotspot\":[";
    else o << "],\"hotspot\":[";
    for (size_t i = 0; i < s.hotspot.size(); i++) o << (i ? "," : "") << q(s.hotspot[i]);
    o << "],\"audio\":[";
    for (size_t i = 0; i < s.audio.size(); i++) o << (i ? "," : "") << q(s.audio[i]);
    o << "],\"clients\":[";
    for (size_t i = 0; i < s.clients.size(); i++) o << (i ? "," : "") << q(s.clients[i]);
    o << "],\"shm\":[";
    for (size_t i = 0; i < s.shm.size(); i++) o << (i ? "," : "") << q(s.shm[i]);
    o << "],\"hud\":{\"state\":" << q(s.hud_state) << ",\"size\":" << q(s.hud_size) << ",\"fps\":" << num(s.hud_fps);
    if (!s.hud_error.empty()) o << ",\"error\":" << q(s.hud_error);
    o << "},\"cluster\":{\"state\":" << q(s.cl_state) << ",\"size\":" << q(s.cl_size) << ",\"fps\":" << num(s.cl_fps);
    if (!s.cl_error.empty()) o << ",\"error\":" << q(s.cl_error);
    o << "},\"version\":" << q(s.version) << ",\"ts\":" << ts << "}\n";
    return o.str();
}

bool write_file_atomic(const std::string &path, const std::string &text)
{
    std::string tmp = path + ".tmp";
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (fd < 0) return false;
    fchmod(fd, 0644);
    bool ok = write(fd, text.data(), text.size()) == (ssize_t)text.size();
    close(fd);
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) {
        unlink(tmp.c_str());
        return false;
    }
    return true;
}

std::string read_word(const std::string &path, std::string *rest)
{
    int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return "";
    char buf[256];
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return "";
    buf[n] = 0;
    std::istringstream in(buf);
    std::string w;
    in >> w;
    if (rest) {
        std::string r;
        in >> r;
        *rest = r;
    }
    return w;
}

int64_t epoch_ms()
{
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    return int64_t(tv.tv_sec) * 1000 + tv.tv_usec / 1000;
}

bool hud_wanted(const std::string &path, int64_t now, int64_t max_age)
{
    std::string ts;
    if (read_word(path, &ts) != "on") return false;
    char *end = nullptr;
    long long t = strtoll(ts.c_str(), &end, 10);
    if (!end || *end || ts.empty()) return false;
    int64_t age = now - (int64_t)t;
    return age >= -max_age && age <= max_age;
}

void heartbeat_view(const std::string &path, View *v)
{
    *v = View();
    int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return;
    char buf[256];
    ssize_t n = read(fd, buf, sizeof buf - 1);
    close(fd);
    if (n <= 0) return;
    buf[n] = 0;
    std::istringstream in(buf);
    std::string w;
    while (in >> w) {
        int n = 0;
        if (sscanf(w.c_str(), "zoom=%d", &n) == 1) v->zoom = n < 10 ? 10 : n > 400 ? 400 : n;
        else if (sscanf(w.c_str(), "dx=%d", &n) == 1) v->dx = n < -100 ? -100 : n > 100 ? 100 : n;
        else if (sscanf(w.c_str(), "dy=%d", &n) == 1) v->dy = n < -100 ? -100 : n > 100 ? 100 : n;
        else if (sscanf(w.c_str(), "bright=%d", &n) == 1) v->bright = n < 5 ? 5 : n > 100 ? 100 : n;
    }
}

std::vector<std::string> shm_videos(const std::string &dir)
{
    std::vector<std::string> out;
    DIR *d = opendir(dir.c_str());
    if (!d) return out;
    while (struct dirent *e = readdir(d)) {
        if (strncmp(e->d_name, "mgu-video-", 10) != 0 || strstr(e->d_name, ".tmp")) continue;
        std::string p = dir + "/" + e->d_name;
        struct stat st;
        if (lstat(p.c_str(), &st) != 0) continue;
        char line[256];
        if (!S_ISREG(st.st_mode)) {
            snprintf(line, sizeof line, "%s not a regular file", e->d_name);
        } else {
            uint32_t h[8] = {0};
            int fd = open(p.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
            ssize_t n = fd >= 0 ? read(fd, h, sizeof h) : -1;
            if (fd >= 0) close(fd);
            if (n == (ssize_t)sizeof h && h[0] == 0x4656474d)
                snprintf(line, sizeof line, "%s %ux%u seq %u uid %u", e->d_name, h[2], h[3], h[4], (unsigned)st.st_uid);
            else
                snprintf(line, sizeof line, "%s no video header (%lld B) uid %u", e->d_name, (long long)st.st_size,
                         (unsigned)st.st_uid);
        }
        out.push_back(line);
    }
    closedir(d);
    std::sort(out.begin(), out.end());
    return out;
}

bool prepare_run_dir(const std::string &dir, const std::string &group, std::string *err)
{
    if (mkdir(dir.c_str(), 0775) != 0 && errno != EEXIST) {
        *err = dir + ": " + strerror(errno);
        return false;
    }
    struct stat st;
    if (lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
        *err = dir + " is not a folder";
        return false;
    }
    /* a group name, or its number (mgu-repo.json's {app_gid}) */
    gid_t gid = (gid_t)-1;
    char *end = nullptr;
    unsigned long n = group.empty() ? 0 : strtoul(group.c_str(), &end, 10);
    if (!group.empty() && end && !*end) gid = (gid_t)n;
    else if (struct group *g = group.empty() ? nullptr : getgrnam(group.c_str())) gid = g->gr_gid;
    if (gid != (gid_t)-1 && geteuid() == 0 && chown(dir.c_str(), 0, gid) != 0) {
        *err = dir + ": chown: " + strerror(errno);
        return false;
    }
    if (chmod(dir.c_str(), 0775) != 0 && geteuid() == 0) {
        *err = dir + ": chmod: " + strerror(errno);
        return false;
    }
    return true;
}

}  // namespace apd
