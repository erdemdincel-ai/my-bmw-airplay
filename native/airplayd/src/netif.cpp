// SPDX-License-Identifier: GPL-3.0-or-later
#include "netif.h"

#include <arpa/inet.h>
#include <dirent.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <ctype.h>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>

namespace apd {

static const char *kComment = "mybmw-airplay";

std::vector<NetIf> list_ifs()
{
    std::vector<NetIf> out;
    struct ifaddrs *ifa = nullptr;
    if (getifaddrs(&ifa) != 0) return out;
    for (struct ifaddrs *p = ifa; p; p = p->ifa_next) {
        if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET) continue;
        if (p->ifa_flags & IFF_LOOPBACK) continue;
        NetIf n;
        n.name = p->ifa_name;
        n.addr = ((struct sockaddr_in *)p->ifa_addr)->sin_addr.s_addr;
        char buf[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &n.addr, buf, sizeof buf);
        n.ip = buf;
        n.up = (p->ifa_flags & IFF_UP) && (p->ifa_flags & IFF_RUNNING);
        out.push_back(n);
    }
    freeifaddrs(ifa);
    return out;
}

NetIf pick_if(const std::vector<NetIf> &ifs, const std::string &want)
{
    if (!want.empty()) {
        for (const NetIf &n : ifs)
            if (n.name == want) return n;
        return NetIf();
    }
    static const char *exact[] = {"wlan_bridge"};
    static const char *prefixes[] = {"wlan", "uap", "ap", "wl", "p2p"};
    for (const char *e : exact)
        for (const NetIf &n : ifs)
            if (n.up && n.name == e) return n;
    for (const char *pre : prefixes)
        for (const NetIf &n : ifs)
            if (n.up && n.name.compare(0, strlen(pre), pre) == 0) return n;
    return NetIf();
}

std::vector<std::string> split_list(const std::string &s)
{
    std::vector<std::string> v;
    size_t i = 0;
    while (i <= s.size()) {
        size_t j = s.find(',', i);
        if (j == std::string::npos) j = s.size();
        if (j > i) v.push_back(s.substr(i, j - i));
        i = j + 1;
    }
    return v;
}

static bool wireless_name(const std::string &n)
{
    static const char *prefixes[] = {"wlan", "uap", "ap", "wl", "p2p"};
    for (const char *pre : prefixes)
        if (n.compare(0, strlen(pre), pre) == 0) return true;
    return false;
}

NetIf pick_ifs(const std::vector<NetIf> &ifs, const std::string &want)
{
    std::vector<NetIf> got;
    auto add = [&](const NetIf &n) {
        if (n.name.empty() || !n.addr) return;
        for (const NetIf &g : got)
            if (g.name == n.name || g.addr == n.addr) return;
        got.push_back(n);
    };
    if (!want.empty()) {
        for (const std::string &w : split_list(want)) add(pick_if(ifs, w));
    } else {
        add(pick_if(ifs, ""));
        for (const NetIf &n : ifs)
            if (n.up && wireless_name(n.name)) add(n);
    }
    NetIf r;
    for (const NetIf &g : got) {
        if (r.name.empty()) {
            r = g;
            continue;
        }
        r.name += "," + g.name;
        r.ip += "," + g.ip;
    }
    return r;
}

std::vector<char> mac_of(const std::string &ifname)
{
    std::vector<char> mac;
    std::ifstream f("/sys/class/net/" + ifname + "/address");
    std::string s;
    if (f && std::getline(f, s)) {
        unsigned b[6];
        if (sscanf(s.c_str(), "%x:%x:%x:%x:%x:%x", &b[0], &b[1], &b[2], &b[3], &b[4], &b[5]) == 6 &&
            (b[0] | b[1] | b[2] | b[3] | b[4] | b[5])) {
            for (unsigned v : b) mac.push_back((char)v);
            return mac;
        }
    }
    /* none: one made from the host name, locally administered, unicast */
    char host[64] = "mgu";
    gethostname(host, sizeof host - 1);
    uint32_t h = 2166136261u;
    for (const char *c = host; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
    mac = {(char)0x02, (char)0x42, (char)(h >> 24), (char)(h >> 16), (char)(h >> 8), (char)h};
    return mac;
}

/* Runs nft with args; its output in *out. -1: no nft. */
static int run_nft(const std::vector<std::string> &args, std::string *out)
{
    int pipefd[2];
    if (pipe(pipefd) != 0) return -1;
    pid_t pid = fork();
    if (pid < 0) {
        close(pipefd[0]);
        close(pipefd[1]);
        return -1;
    }
    if (pid == 0) {
        dup2(pipefd[1], 1);
        dup2(pipefd[1], 2);
        close(pipefd[0]);
        close(pipefd[1]);
        std::vector<char *> av;
        av.push_back((char *)"nft");
        for (const std::string &a : args) av.push_back((char *)a.c_str());
        av.push_back(nullptr);
        const char *nft = getenv("APD_NFT");
        if (nft) execv(nft, av.data());
        execvp("nft", av.data());
        _exit(127);
    }
    close(pipefd[1]);
    char buf[4096];
    ssize_t n;
    out->clear();
    while ((n = read(pipefd[0], buf, sizeof buf)) > 0) out->append(buf, (size_t)n);
    close(pipefd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    if (WIFEXITED(st) && WEXITSTATUS(st) == 127) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}

/* Handles of our tagged rules; false without the chain or nft. */
static bool tagged(std::vector<std::string> *handles, std::vector<std::string> *all, std::string *err)
{
    std::string out;
    int rc = run_nft({"-a", "list", "chain", "ip", "filter", "input"}, &out);
    if (rc != 0) {
        if (rc > 0 && out.find("No such file or directory") == std::string::npos) *err = out.substr(0, 200);
        return false;
    }
    std::istringstream in(out);
    std::string line;
    while (std::getline(in, line)) {
        size_t h = line.find("# handle ");
        if (h == std::string::npos || line.find("chain ") != std::string::npos) continue;
        std::string id = line.substr(h + 9);
        while (!id.empty() && (id.back() == ' ' || id.back() == '\r')) id.pop_back();
        all->push_back(line);
        if (line.find(std::string("comment \"") + kComment + "\"") != std::string::npos) handles->push_back(id);
    }
    return true;
}

static std::string last_if, last_ports;

std::string Ports::text() const
{
    char b[96];
    snprintf(b, sizeof b, "tcp %u,%u udp %u,%u,%u", tcp_main, tcp_mirror, udp[0], udp[1], udp[2]);
    return b;
}

/* Can we bind it? TCP with SO_REUSEADDR (our own last run's TIME_WAIT is no
 * owner), UDP without (any socket on it is one). */
static bool port_free(bool tcp, unsigned short port)
{
    int fd = socket(AF_INET, tcp ? SOCK_STREAM : SOCK_DGRAM, 0);
    if (fd < 0) return false;
    int one = 1;
    if (tcp) setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    bool ok = bind(fd, (struct sockaddr *)&a, sizeof a) == 0 && (!tcp || listen(fd, 1) == 0);
    close(fd);
    return ok;
}

/* Socket inodes on a local port, from /proc/net/{tcp,tcp6,udp,udp6} (TCP:
 * listeners only). */
static std::set<std::string> port_inodes(bool tcp, unsigned short port)
{
    std::set<std::string> out;
    for (const char *f : tcp ? std::vector<const char *>{"/proc/net/tcp", "/proc/net/tcp6"}
                             : std::vector<const char *>{"/proc/net/udp", "/proc/net/udp6"}) {
        std::ifstream in(f);
        std::string line;
        std::getline(in, line);
        while (std::getline(in, line)) {
            std::istringstream ls(line);
            std::string sl, local, remote, st, q, tr, rt, uid, to, inode;
            ls >> sl >> local >> remote >> st >> q >> tr >> rt >> uid >> to >> inode;
            size_t c = local.rfind(':');
            if (c == std::string::npos) continue;
            unsigned p = (unsigned)strtoul(local.c_str() + c + 1, nullptr, 16);
            if (p != port || (tcp && st != "0A")) continue;
            if (!inode.empty() && inode != "0") out.insert(inode);
        }
    }
    return out;
}

std::string port_users(bool tcp, unsigned short port)
{
    std::set<std::string> inodes = port_inodes(tcp, port);
    if (inodes.empty()) return "";
    std::set<std::string> who;
    DIR *proc = opendir("/proc");
    if (proc) {
        while (struct dirent *e = readdir(proc)) {
            if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
            std::string base = std::string("/proc/") + e->d_name;
            DIR *fds = opendir((base + "/fd").c_str());
            if (!fds) continue;
            bool hit = false;
            while (struct dirent *f = readdir(fds)) {
                char target[64];
                ssize_t n = readlink((base + "/fd/" + f->d_name).c_str(), target, sizeof target - 1);
                if (n <= 0) continue;
                target[n] = 0;
                if (strncmp(target, "socket:[", 8) == 0 && inodes.count(std::string(target + 8, strlen(target + 8) - 1))) {
                    hit = true;
                    break;
                }
            }
            closedir(fds);
            if (hit) {
                std::ifstream c(base + "/comm");
                std::string name;
                std::getline(c, name);
                who.insert(name + "[" + e->d_name + "]");
            }
        }
        closedir(proc);
    }
    std::string s;
    for (const std::string &w : who) s += (s.empty() ? "" : " ") + w;
    return s.empty() ? "?" : s;
}

std::vector<std::string> airplay_port_users()
{
    std::vector<std::string> out;
    static const unsigned short tcp[] = {7000, 7001, 7100}, udp[] = {5353, 6000, 6001, 7011};
    for (unsigned short p : tcp) {
        std::string u = port_users(true, p);
        if (!u.empty()) out.push_back("tcp " + std::to_string(p) + " " + u);
    }
    for (unsigned short p : udp) {
        std::string u = port_users(false, p);
        if (!u.empty()) out.push_back("udp " + std::to_string(p) + " " + u);
    }
    return out;
}

bool pick_ports(Ports *p, std::vector<std::string> *busy)
{
    *busy = airplay_port_users();
    for (int k = -1; k < 10; k++) {
        Ports c;
        if (k >= 0) {
            c.tcp_main = (unsigned short)(47000 + 10 * k);
            c.tcp_mirror = (unsigned short)(47100 + 10 * k);
            c.udp[0] = (unsigned short)(46000 + 10 * k);
            c.udp[1] = (unsigned short)(46001 + 10 * k);
            c.udp[2] = (unsigned short)(47011 + 10 * k);
        }
        if (port_free(true, c.tcp_main) && port_free(true, c.tcp_mirror) && port_free(false, c.udp[0]) &&
            port_free(false, c.udp[1]) && port_free(false, c.udp[2])) {
            *p = c;
            return true;
        }
    }
    return false;
}

std::string firewall_ensure(const std::string &ifname, const Ports &p)
{
    std::vector<std::string> names = split_list(ifname);
    std::vector<std::string> mine, all;
    std::string err;
    if (!tagged(&mine, &all, &err)) return err.empty() ? "absent" : "error: " + err;
    /* ours are kept while they are the first rules, for these interfaces and these ports */
    size_t want = 2 * names.size();
    bool first = mine.size() == want && all.size() >= want;
    for (size_t i = 0; first && i < want; i++) first = all[i].find(kComment) != std::string::npos;
    if (first && ifname == last_if && p.text() == last_ports) return "kept";
    std::string out;
    for (const std::string &h : mine) run_nft({"delete", "rule", "ip", "filter", "input", "handle", h}, &out);
    char tcp[64], udp[64];
    snprintf(tcp, sizeof tcp, "{ %u, %u }", p.tcp_main, p.tcp_mirror);
    snprintf(udp, sizeof udp, "{ 5353, %u, %u, %u }", p.udp[0], p.udp[1], p.udp[2]);
    std::string c = std::string("\"") + kComment + "\"";
    /* two rules an interface (no set of names: an older nft on the unit may not take one) */
    for (const std::string &n : names) {
        std::string q = "\"" + n + "\"";
        if (run_nft({"insert", "rule", "ip", "filter", "input", "iifname", q, "udp", "dport", udp, "accept", "comment", c},
                    &out) != 0)
            return "error: " + out.substr(0, 200);
        if (run_nft({"insert", "rule", "ip", "filter", "input", "iifname", q, "tcp", "dport", tcp, "accept", "comment", c},
                    &out) != 0)
            return "error: " + out.substr(0, 200);
    }
    last_if = ifname;
    last_ports = p.text();
    return "added";
}

void firewall_close()
{
    std::vector<std::string> mine, all;
    std::string err, out;
    if (!tagged(&mine, &all, &err)) return;
    for (const std::string &h : mine) run_nft({"delete", "rule", "ip", "filter", "input", "handle", h}, &out);
    last_if.clear();
    last_ports.clear();
}

static std::string conf_ap(const std::string &path)
{
    std::ifstream f(path);
    if (!f) return "";
    std::string line, iface, bridge, ssid, pass, psk, hidden, driver;
    while (std::getline(f, line)) {
        size_t eq = line.find('=');
        if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "interface") iface = v;
        else if (k == "bridge") bridge = v;
        else if (k == "ssid" || k == "ssid2") ssid = v;
        else if (k == "wpa_passphrase") pass = v;
        else if (k == "wpa_psk" || k == "wpa_psk_file") psk = k;
        else if (k == "ignore_broadcast_ssid" && v != "0") hidden = " (hidden)";
    }
    if (ssid.empty() && iface.empty()) return "";
    std::string r = (bridge.empty() ? iface : bridge) + " ssid " + (ssid.empty() ? "?" : ssid);
    if (!pass.empty()) r += " pass " + pass;
    else if (!psk.empty()) r += " pass ? (" + psk + ")";
    return r + hidden;
}

std::vector<std::string> hotspot_info(const std::string &proc)
{
    std::vector<std::string> out;
    std::vector<std::string> seen;
    DIR *d = opendir(proc.c_str());
    bool any = false;
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (!isdigit((unsigned char)e->d_name[0])) continue;
            std::string base = proc + "/" + e->d_name;
            std::ifstream c(base + "/comm");
            std::string comm;
            if (!c || !std::getline(c, comm) || comm != "hostapd") continue;
            any = true;
            std::ifstream cl(base + "/cmdline");
            std::string all((std::istreambuf_iterator<char>(cl)), std::istreambuf_iterator<char>());
            std::vector<std::string> args;
            size_t i = 0;
            while (i < all.size()) {
                size_t j = all.find('\0', i);
                if (j == std::string::npos) j = all.size();
                args.push_back(all.substr(i, j - i));
                i = j + 1;
            }
            bool found = false;
            for (size_t k = 1; k < args.size(); k++) {
                const std::string &a = args[k];
                if (a.empty() || a[0] == '-') continue;
                if (std::find(seen.begin(), seen.end(), a) != seen.end()) {
                    found = true;
                    continue;
                }
                std::string r = conf_ap(a);
                if (r.empty() && a[0] != '/') r = conf_ap(base + "/cwd/" + a);
                if (!r.empty()) {
                    seen.push_back(a);
                    out.push_back(r);
                    found = true;
                }
            }
            if (!found) {
                std::string cmd;
                for (const std::string &a : args) cmd += (cmd.empty() ? "" : " ") + a;
                out.push_back("hostapd[" + std::string(e->d_name) + "] " + cmd.substr(0, 60) + ": config not readable");
            }
        }
        closedir(d);
    }
    if (!any) out.push_back("no hostapd running");
    return out;
}

std::vector<std::string> net_clients(const std::string &ifnames, const std::string &arp)
{
    std::vector<std::string> out, names = split_list(ifnames);
    std::ifstream f(arp);
    std::string line;
    std::getline(f, line);   // header
    while (std::getline(f, line)) {
        char ip[64], hw[64], mask[64], dev[64];
        unsigned type, flags;
        if (sscanf(line.c_str(), "%63s 0x%x 0x%x %63s %63s %63s", ip, &type, &flags, hw, mask, dev) != 6) continue;
        if (!(flags & 0x2)) continue;   // incomplete: nobody answered
        if (std::find(names.begin(), names.end(), dev) == names.end()) continue;
        out.push_back(std::string(dev) + " " + ip);
    }
    return out;
}

std::vector<std::string> audio_info(const std::string &proc)
{
    std::vector<std::string> out;
    {
        std::ifstream f(proc + "/asound/cards");
        std::string line;
        while (std::getline(f, line)) {
            /* " 0 [Card           ]: driver - long name" */
            size_t a = line.find_first_not_of(' ');
            if (a == std::string::npos || !isdigit((unsigned char)line[a])) continue;
            size_t c = line.find("]: ");
            std::string name = c == std::string::npos ? line.substr(a) : line.substr(c + 3);
            out.push_back("card " + line.substr(a, line.find(' ', a) - a) + " " + name.substr(0, 50));
        }
        if (!f.is_open()) out.push_back("no /proc/asound");
    }
    {
        std::ifstream f(proc + "/asound/pcm");
        std::string line;
        int n = 0;
        while (std::getline(f, line) && n < 12) {
            /* "00-03: name : desc : playback 1 : capture 1" */
            if (line.find("playback") == std::string::npos) continue;
            size_t c = line.find(": ");
            size_t d = c == std::string::npos ? std::string::npos : line.find(" :", c + 2);
            std::string id = line.substr(0, line.find(':'));
            std::string name = c == std::string::npos ? "" : line.substr(c + 2, d == std::string::npos ? 30 : d - c - 2);
            out.push_back("pcm " + id + " " + name.substr(0, 30));
            n++;
        }
    }
    DIR *dir = opendir(proc.c_str());
    if (dir) {
        static const char *keys[] = {"pulse", "pipewire", "audio", "Audio", "jack", "alsa", "sound", "Sound", "amp"};
        struct dirent *e;
        int n = 0;
        while ((e = readdir(dir)) && n < 10) {
            if (!isdigit((unsigned char)e->d_name[0])) continue;
            std::ifstream c(proc + "/" + e->d_name + "/comm");
            std::string comm;
            if (!c || !std::getline(c, comm)) continue;
            for (const char *k : keys)
                if (comm.find(k) != std::string::npos) {
                    out.push_back("proc " + comm + "[" + e->d_name + "]");
                    n++;
                    break;
                }
        }
        closedir(dir);
    }
    return out;
}

}  // namespace apd
