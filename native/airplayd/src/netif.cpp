// SPDX-License-Identifier: GPL-3.0-or-later
#include "netif.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <fstream>
#include <sstream>

namespace apd {

const unsigned short kTcpPorts[3] = {7100, 7000, 7001};
const unsigned short kUdpPorts[3] = {6000, 6001, 7011};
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

static std::string last_if;

std::string firewall_ensure(const std::string &ifname)
{
    std::vector<std::string> mine, all;
    std::string err;
    if (!tagged(&mine, &all, &err)) return err.empty() ? "absent" : "error: " + err;
    /* ours are kept while they are the first rules and for this interface */
    if (mine.size() == 2 && all.size() >= 2 && ifname == last_if &&
        all[0].find(kComment) != std::string::npos && all[1].find(kComment) != std::string::npos)
        return "kept";
    std::string out;
    for (const std::string &h : mine) run_nft({"delete", "rule", "ip", "filter", "input", "handle", h}, &out);
    char tcp[64], udp[64];
    snprintf(tcp, sizeof tcp, "{ %u, %u, %u }", kTcpPorts[0], kTcpPorts[1], kTcpPorts[2]);
    snprintf(udp, sizeof udp, "{ 5353, %u, %u, %u }", kUdpPorts[0], kUdpPorts[1], kUdpPorts[2]);
    std::string q = "\"" + ifname + "\"", c = std::string("\"") + kComment + "\"";
    if (run_nft({"insert", "rule", "ip", "filter", "input", "iifname", q, "udp", "dport", udp, "accept", "comment", c},
                &out) != 0)
        return "error: " + out.substr(0, 200);
    if (run_nft({"insert", "rule", "ip", "filter", "input", "iifname", q, "tcp", "dport", tcp, "accept", "comment", c},
                &out) != 0)
        return "error: " + out.substr(0, 200);
    last_if = ifname;
    return "added";
}

void firewall_close()
{
    std::vector<std::string> mine, all;
    std::string err, out;
    if (!tagged(&mine, &all, &err)) return;
    for (const std::string &h : mine) run_nft({"delete", "rule", "ip", "filter", "input", "handle", h}, &out);
    last_if.clear();
}

}  // namespace apd
