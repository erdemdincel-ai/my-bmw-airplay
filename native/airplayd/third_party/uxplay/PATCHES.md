# Changes to UxPlay's lib/ (commit in COMMIT)

- `lib/mdnsd/mdnsd.c`, `mdns_get_default_ipv4()`: when the environment
  variable `MDNSD_IPV4` holds an IPv4 address, that address is the one the
  mDNS responder answers with and joins 224.0.0.251 on, in place of the
  default route's. airplayd sets it to the car's Wi-Fi interface
  (`wlan_bridge` on MGU) so the iPhone on the car's hotspot sees the receiver
  even when the default route points to another network.

- `lib/mdnsd/mdnsd.c`, several interfaces: `MDNSD_IPV4` may hold a
  comma-separated list (the car's hotspot and the Wi-Fi it is a client of).
  The responder joins the group on each address, learns the interface a
  question came in on (`IP_PKTINFO`), answers with that interface's address
  and sends out of it (`IP_MULTICAST_IF`), and announces on each. A question
  from an interface not in the list is answered too, with that interface's
  own address (0.1.5: 0.1.2-0.1.4 ignored them, and the iPhone no longer saw
  the receiver); the group is joined on every IPv4 interface.
- `lib/mdnsd/mdnsd.c` / `mdnsd.h`, `mdnsd_stats()`: questions received and
  answered per interface since start, for airplayd's diagnostics.

Nothing else is changed. UxPlay is GPL-3.0 (LICENSE); airplayd, which links
it, is GPL-3.0-or-later.
