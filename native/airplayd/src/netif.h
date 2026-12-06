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

/* The interface's MAC as 6 bytes; a stable made-up one (locally
 * administered) when it has none. */
std::vector<char> mac_of(const std::string &ifname);

/* The ports the receiver listens on (fixed, so the firewall rule can name
 * them): TCP 7000 (AirPlay), 7001, 7100 (mirroring data); UDP 5353 (mDNS),
 * 6000 (timing), 6001 (control), 7011 (audio). */
extern const unsigned short kTcpPorts[3];   // {7100, 7000, 7001}: raop_set_tcp_ports' order
extern const unsigned short kUdpPorts[3];   // {6000, 6001, 7011}: raop_set_udp_ports' order

/* Keeps one rule tagged "mybmw-airplay" in nft's ip filter input that
 * accepts those ports on ifname (the unit's firewall drops the rest).
 * Returns "added", "kept", "absent" (no such table/chain or no nft: nothing
 * to do) or "error: ...". */
std::string firewall_ensure(const std::string &ifname);
void firewall_close();

}  // namespace apd

#endif
