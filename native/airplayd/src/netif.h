// SPDX-License-Identifier: GPL-3.0-or-later
/* The network the iPhone reaches the head unit on, and the head unit's
 * firewall rule for it. */
#ifndef AIRPLAYD_NETIF_H
#define AIRPLAYD_NETIF_H

#include <stdint.h>
#include <string>
#include <vector>

namespace apd {

struct NetIf {
    std::string name;
    std::string ip;        // dotted IPv4
    uint32_t addr = 0;     // network order
    bool up = false;
};

/* Every interface with an IPv4 address, loopback left out. */
std::vector<NetIf> list_ifs();

/* The one to advertise on: `want` when it is set and has an address, else
 * the first of the preferred wireless names (the car's own Wi-Fi hotspot is
 * wlan_bridge on MGU; then wlan*, uap*, ap*, wl*, p2p*). Empty name: none. */
NetIf pick_if(const std::vector<NetIf> &ifs, const std::string &want);

/* Every network to advertise on, pick_if()'s first, then the other wireless
 * ones that are up (the car may be a client of another Wi-Fi, e.g. the home
 * one, on wlan0, besides its own hotspot). `want` may list names, comma
 * separated. Merged into one NetIf: names and ips comma separated, addr the
 * first's. Empty name: none. */
NetIf pick_ifs(const std::vector<NetIf> &ifs, const std::string &want);
std::vector<std::string> split_list(const std::string &s);

/* The interface's MAC as 6 bytes; a stable made-up one (locally
 * administered) when it has none. */
std::vector<char> mac_of(const std::string &ifname);

/* The ports the receiver listens on, fixed so the firewall rule can name
 * them: TCP main (AirPlay, advertised over mDNS) and mirror (the stream);
 * UDP timing, control and audio; UDP 5353 for mDNS. The standard block is
 * TCP 7000/7100, UDP 6000/6001/7011; the head unit's own AirPlay stack
 * (wireless CarPlay) may hold some of them, so pick_ports() takes the first
 * block whose ports are all free: the standard one, then 47000+10k... */
struct Ports {
    unsigned short tcp_main = 7000, tcp_mirror = 7100;
    unsigned short udp[3] = {6000, 6001, 7011};
    std::string text() const;   // "tcp 7000,7100 udp 6000,6001,7011"
};
/* busy: what holds the standard ports ("tcp 7000 carplay[812]"), for the log
 * and the app's diagnostics. False: no free block. */
bool pick_ports(Ports *p, std::vector<std::string> *busy);
/* Who listens on a port: "name[pid]" for each process, from /proc. */
std::string port_users(bool tcp, unsigned short port);
/* Every TCP listener and UDP socket of the head unit on the ports AirPlay
 * and mDNS use (5353, 7000, 7001, 7100, 6000, 6001, 7011), with their
 * processes: what the app shows when the receiver cannot start. */
std::vector<std::string> airplay_port_users();

/* Keeps one rule tagged "mybmw-airplay" in nft's ip filter input that
 * accepts ports p (and UDP 5353) on ifname (the unit's firewall drops the rest).
 * Returns "added", "kept", "absent" (no such table/chain or no nft: nothing
 * to do) or "error: ...". */
std::string firewall_ensure(const std::string &ifnames, const Ports &p);   // comma separated
void firewall_close();

/* The car's own Wi-Fi access points as hostapd runs them: "wlan_bridge ssid
 * <name> pass <passphrase> (hidden)" each, from the hostapd processes' config
 * files; or why none is known. What the driver needs to join the iPhone to
 * the car's Wi-Fi outside of CarPlay. */
std::vector<std::string> hotspot_info(const std::string &proc = "/proc");
/* The devices the head unit has talked to lately on these interfaces (comma
 * separated), from the ARP table: "wlan_bridge 172.16.222.10", ... */
std::vector<std::string> net_clients(const std::string &ifnames, const std::string &arp = "/proc/net/arp");

/* What the head unit has for sound, for the next step (AirPlay audio): ALSA
 * cards and playback devices (/proc/asound) and sound daemons running
 * ("proc pulseaudio[812]"). */
std::vector<std::string> audio_info(const std::string &proc = "/proc");

}  // namespace apd

#endif
