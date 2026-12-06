# Changes to UxPlay's lib/ (commit in COMMIT)

- `lib/mdnsd/mdnsd.c`, `mdns_get_default_ipv4()`: when the environment
  variable `MDNSD_IPV4` holds an IPv4 address, that address is the one the
  mDNS responder answers with and joins 224.0.0.251 on, in place of the
  default route's. airplayd sets it to the car's Wi-Fi interface
  (`wlan_bridge` on MGU) so the iPhone on the car's hotspot sees the receiver
  even when the default route points to another network.

Nothing else is changed. UxPlay is GPL-3.0 (LICENSE); airplayd, which links
it, is GPL-3.0-or-later.
