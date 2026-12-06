// SPDX-License-Identifier: GPL-3.0-or-later
/* airplayd's parts on the host: the atlas operations, the renderer video
 * file, the status file and the app's heartbeat, the HUD target size, and
 * the pipeline from access units to the video file through the decoder
 * against waze-on-cluster's fake MSDK (fake_msdk.h). */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "atlas_ops.h"
#include "fake_msdk.h"
#include "hud_feed.h"
#include "netif.h"
#include "pipeline.h"
#include "status.h"
#include "video_out.h"

static int failures = 0;
#define CHECK(c)                                                       \
    do {                                                               \
        if (!(c)) {                                                    \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            failures++;                                                \
        }                                                              \
    } while (0)

static std::vector<uint8_t> slurp(const std::string &p)
{
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
static uint32_t word(const std::vector<uint8_t> &b, int i)
{
    uint32_t v;
    memcpy(&v, b.data() + 4 * i, 4);
    return v;
}

static void test_atlas()
{
    /* 4x2: Y 0..7, U 100 101, V 200 201 (one chroma row) */
    std::vector<uint8_t> a = {0, 1, 2, 3, 4, 5, 6, 7, 100, 101, 200, 201};
    std::vector<uint8_t> i420(12);
    apd::atlas_to_i420(a.data(), 4, 2, i420.data());
    std::vector<uint8_t> want = {0, 1, 2, 3, 4, 5, 6, 7, 100, 101, 200, 201};
    CHECK(i420 == want);
    /* 8x4 to I420: U rows then V rows */
    std::vector<uint8_t> b(apd::atlas_bytes(8, 4));
    for (size_t i = 0; i < b.size(); i++) b[i] = (uint8_t)i;
    std::vector<uint8_t> o(b.size());
    apd::atlas_to_i420(b.data(), 8, 4, o.data());
    CHECK(o[32] == 32 && o[33] == 33 && o[36] == 40);   // U row 0, then U row 1 (atlas row 1 starts at 40)
    CHECK(o[40] == 36 && o[44] == 44);                  // V row 0 is atlas 36.., V row 1 atlas 44..

    /* fit: a 16:9 grey picture into 800x480: bars above and below */
    std::vector<uint8_t> src(apd::atlas_bytes(1280, 720));
    memset(src.data(), 200, 1280 * 720);
    memset(src.data() + 1280 * 720, 90, src.size() - 1280 * 720);
    std::vector<uint8_t> dst;
    apd::atlas_fit(src.data(), 1280, 720, &dst, 800, 480);
    CHECK(dst.size() == apd::atlas_bytes(800, 480));
    /* 800 wide -> 450 high, rounded to 450, centred at y 14 (even) */
    CHECK(dst[0] == 16 && dst[size_t(479) * 800] == 16);
    CHECK(dst[size_t(14) * 800 + 400] == 200 && dst[size_t(13) * 800 + 400] == 16);
    CHECK(dst[size_t(14 + 449) * 800 + 10] == 200 && dst[size_t(14 + 450) * 800 + 10] == 16);
    const uint8_t *uv = dst.data() + 800 * 480;
    CHECK(uv[0] == 128 && uv[size_t(7) * 800 + 10] == 90 && uv[size_t(7) * 800 + 410] == 90);
    /* portrait into the same: bars left and right */
    std::vector<uint8_t> p(apd::atlas_bytes(888, 1920), 200);
    apd::atlas_fit(p.data(), 888, 1920, &dst, 800, 480);
    CHECK(dst[240 * 800 + 10] == 16 && dst[240 * 800 + 400] == 200);

    apd::atlas_test(&dst, 320, 240, 0.5);
    CHECK(dst.size() == apd::atlas_bytes(320, 240) && dst[0] == 235);
}

static void test_video_out()
{
    const std::string path = "/tmp/apd-test-video";
    unlink(path.c_str());
    apd::VideoOut v;
    std::string err;
    CHECK(v.open(path, 3, &err));
    std::vector<uint8_t> a(apd::atlas_bytes(32, 16), 50);
    CHECK(v.write_atlas(a.data(), 32, 16, &err));
    std::vector<uint8_t> b = slurp(path);
    CHECK(b.size() == 64 + 3 * 32 * 16 * 3 / 2);
    CHECK(word(b, 0) == 0x4656474d && word(b, 1) == 1 && word(b, 2) == 32 && word(b, 3) == 16);
    CHECK(word(b, 4) == 1 && word(b, 5) == 1 && word(b, 6) == 3 && word(b, 7) == 1 && word(b, 8) == 0);
    CHECK(b[64 + 768] == 50);   // slot 1
    a.assign(a.size(), 60);
    CHECK(v.write_atlas(a.data(), 32, 16, &err));
    CHECK(v.write_atlas(a.data(), 32, 16, &err));
    b = slurp(path);
    CHECK(word(b, 4) == 3 && word(b, 5) == 0 && b[64] == 60);   // wrapped to slot 0
    /* a new size: the header follows, the file grows */
    std::vector<uint8_t> c(apd::atlas_bytes(64, 32), 70);
    CHECK(v.write_atlas(c.data(), 64, 32, &err));
    b = slurp(path);
    CHECK(word(b, 2) == 64 && word(b, 3) == 32 && word(b, 4) == 4 && word(b, 5) == 1);
    CHECK(b.size() == 64 + 3 * 64 * 32 * 3 / 2 && b[64 + 3072] == 70);
    CHECK(!v.write_atlas(c.data(), 63, 32, &err) && err.find("bad video size") == 0);
    struct stat st;
    CHECK(stat(path.c_str(), &st) == 0 && (st.st_mode & 0777) == 0644);
    v.close(true);
    CHECK(access(path.c_str(), F_OK) != 0);
    /* never through a link */
    symlink("/tmp/elsewhere", path.c_str());
    CHECK(!v.open(path, 3, &err));
    unlink(path.c_str());
}

static void test_status()
{
    apd::Status s;
    s.state = "streaming";
    s.name = "My \"Bmw\"\n";
    s.device = "iPhone";
    s.width = 1920;
    s.height = 886;
    s.fps = 29.94;
    s.interfaces = {"wlan_bridge 192.168.1.1"};
    std::string j = apd::to_json(s, 123);
    CHECK(j.find("\"state\":\"streaming\"") != std::string::npos);
    CHECK(j.find("\"name\":\"My \\\"Bmw\\\"\\u000a\"") != std::string::npos);
    CHECK(j.find("\"width\":1920,\"height\":886,\"fps\":29.9") != std::string::npos);
    CHECK(j.find("\"hud\":{\"state\":\"off\"") != std::string::npos);
    CHECK(j.find("\"ts\":123}") != std::string::npos);

    const std::string hud = "/tmp/apd-test-hud";
    int64_t now = apd::epoch_ms();
    CHECK(apd::write_file_atomic(hud, "on " + std::to_string(now - 500) + "\n"));
    CHECK(apd::hud_wanted(hud, now, 1500));
    CHECK(!apd::hud_wanted(hud, now + 1200, 1500));   // 1.7 s old
    CHECK(apd::write_file_atomic(hud, "off " + std::to_string(now) + "\n"));
    CHECK(!apd::hud_wanted(hud, now, 1500));
    CHECK(apd::write_file_atomic(hud, "on\n"));
    CHECK(!apd::hud_wanted(hud, now, 1500));
    CHECK(apd::write_file_atomic(hud, "on 12x\n"));
    CHECK(!apd::hud_wanted(hud, now, 1500));
    unlink(hud.c_str());
    CHECK(!apd::hud_wanted(hud, now, 1500));
    CHECK(apd::read_word("/tmp/apd-none") == "");
}

static void test_targets()
{
    unsigned w = 0, h = 0;
    CHECK(apd::parse_target("map:1088x480,panel:1920x720,hud:800x480", "hud", &w, &h) && w == 800 && h == 480);
    CHECK(apd::parse_target("hud:480x240", "hud", &w, &h) && w == 480 && h == 240);
    CHECK(!apd::parse_target("map:1088x480,hudx:800x480", "hud", &w, &h));
    CHECK(!apd::parse_target("", "hud", &w, &h));
}

static void test_pipeline()
{
    const std::string path = "/tmp/apd-test-pipe";
    apd::Pipeline p;
    apd::Pipeline::Options o;
    o.video_path = path;
    o.render_node = "/dev/null";
    std::string err;
    CHECK(p.start(o, &err));
    p.keep_latest(true);
    /* a P frame before any SPS is dropped by the decoder */
    std::string au = fake_msdk::access_unit(nullptr, false, 9);
    p.push((const uint8_t *)au.data(), au.size());
    for (int i = 0; i < 10; i++) {
        au = fake_msdk::access_unit(i == 0 ? "1280x720" : nullptr, i == 0, (uint8_t)(20 + i));
        p.push((const uint8_t *)au.data(), au.size());
    }
    for (int i = 0; i < 100 && p.stats().frames < 10; i++) usleep(10000);
    apd::Pipeline::Stats s = p.stats();
    CHECK(s.frames == 10);
    CHECK(s.w == 1280 && s.h == 720);
    std::vector<uint8_t> b = slurp(path);
    CHECK(word(b, 2) == 1280 && word(b, 3) == 720 && word(b, 4) == 10);
    size_t frame = 1280 * 720 * 3 / 2;
    uint32_t slot = word(b, 5);
    CHECK(b.size() >= 64 + 3 * frame && b[64 + slot * frame] == 29 && b[64 + slot * frame + 1280 * 720] == 29);
    std::vector<uint8_t> l;
    uint32_t w = 0, h = 0;
    uint64_t seq = 0;
    CHECK(p.latest(&l, &w, &h, &seq) && w == 1280 && h == 720 && l[0] == 29);
    CHECK(!p.latest(&l, &w, &h, &seq));
    /* the stream ends and starts again at a new size */
    p.end();
    au = fake_msdk::access_unit("1920x886", true, 40);
    p.push((const uint8_t *)au.data(), au.size());
    for (int i = 0; i < 100 && p.stats().frames < 11; i++) usleep(10000);
    s = p.stats();
    CHECK(s.frames == 11 && s.w == 1920 && s.h == 886);
    b = slurp(path);
    CHECK(word(b, 2) == 1920 && word(b, 3) == 886 && word(b, 4) == 11);
    p.stop();
    CHECK(access(path.c_str(), F_OK) != 0);   // removed at stop
}

static void put(const std::string &p, const std::string &text)
{
    std::ofstream f(p, std::ios::binary);
    f << text;
}

static void test_view()
{
    /* a 64x32 source, left half Y 50, right half Y 200, into 64x32 */
    std::vector<uint8_t> src(apd::atlas_bytes(64, 32), 128), out, plain;
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 64; x++) src[y * 64 + x] = x < 32 ? 50 : 200;
    apd::View v;
    apd::atlas_fit_view(src.data(), 64, 32, &out, 64, 32, v);
    apd::atlas_fit(src.data(), 64, 32, &plain, 64, 32);
    CHECK(out == plain);   // 100 %, no move: atlas_fit
    v.zoom = 200;          // twice the size: the centre column at 32 still splits the halves, the edges cut
    apd::atlas_fit_view(src.data(), 64, 32, &out, 64, 32, v);
    CHECK(out[16 * 64 + 2] == 50 && out[16 * 64 + 61] == 200 && out[16 * 64 + 20] == 50 && out[16 * 64 + 44] == 200);
    v.zoom = 50;           // half: black (16) around
    apd::atlas_fit_view(src.data(), 64, 32, &out, 64, 32, v);
    CHECK(out[2 * 64 + 2] == 16 && out[16 * 64 + 20] == 50 && out[16 * 64 + 44] == 200);
    v.zoom = 100;
    v.dx = 25;             // moved right by a quarter: the left 16 columns black, the split at 48
    apd::atlas_fit_view(src.data(), 64, 32, &out, 64, 32, v);
    CHECK(out[16 * 64 + 8] == 16 && out[16 * 64 + 40] == 50 && out[16 * 64 + 52] == 200);
    v.dx = 0;
    v.dy = -50;            // up by half: the bottom half black
    apd::atlas_fit_view(src.data(), 64, 32, &out, 64, 32, v);
    CHECK(out[4 * 64 + 8] == 50 && out[24 * 64 + 8] == 16);

    /* the app's heartbeat carries the framing */
    {
        std::ofstream f("/tmp/apd-unit-hb");
        f << "on 1700000000000 zoom=150 dx=-10 dy=999 bright=40\n";
    }
    apd::View hv;
    apd::heartbeat_view("/tmp/apd-unit-hb", &hv);
    CHECK(hv.zoom == 150 && hv.dx == -10 && hv.dy == 100 && hv.bright == 40);

    /* dimmed: Y toward 16, chroma toward 128 */
    std::vector<uint8_t> dim(apd::atlas_bytes(4, 2), 0);
    for (int i = 0; i < 8; i++) dim[i] = 216;
    for (int i = 8; i < 12; i++) dim[i] = 228;
    apd::atlas_dim(&dim, 4, 2, 50);
    CHECK(dim[0] == 116 && dim[8] == 178);
    apd::atlas_dim(&dim, 4, 2, 100);
    CHECK(dim[0] == 116);
    apd::heartbeat_view("/tmp/apd-unit-none", &hv);
    CHECK(hv.zoom == 100 && hv.dx == 0 && hv.dy == 0);
}

static void test_netif()
{
    using apd::NetIf;
    auto mk = [](const char *name, const char *ip, uint32_t addr) {
        NetIf n;
        n.name = name;
        n.ip = ip;
        n.addr = addr;
        n.up = true;
        return n;
    };
    std::vector<NetIf> ifs = {mk("vlan80", "160.48.199.1", 1), mk("wlan0", "192.168.1.30", 2),
                              mk("wlan_bridge", "172.16.222.97", 3), mk("eth0", "10.0.0.2", 4)};
    /* the hotspot first, then the other Wi-Fi; internal VLANs and wired left out */
    NetIf n = apd::pick_ifs(ifs, "");
    CHECK(n.name == "wlan_bridge,wlan0" && n.ip == "172.16.222.97,192.168.1.30" && n.addr == 3);
    n = apd::pick_ifs(ifs, "eth0,wlan0,nope");
    CHECK(n.name == "eth0,wlan0" && n.addr == 4);
    CHECK(apd::pick_ifs({ifs[0]}, "").name.empty());
    CHECK(apd::split_list("a,,b").size() == 2);

    /* the hotspot from hostapd's config, the passphrase included */
    std::string d = "/tmp/apd-unit-proc";
    if (system(("rm -rf " + d + " && mkdir -p " + d + "/412 " + d + "/77 " + d + "/9").c_str())) {}
    put(d + "/412/comm", "hostapd\n");
    put(d + "/412/cmdline", std::string("/usr/sbin/hostapd\0-B\0", 21) + d + "/ap.conf" + std::string("\0", 1));
    put(d + "/ap.conf", "# car\ninterface=wlan1\nbridge=wlan_bridge\nssid=BMW 12345\nwpa_passphrase=s3cret pass\n"
                        "ignore_broadcast_ssid=0\n");
    put(d + "/77/comm", "hostapd\n");
    put(d + "/77/cmdline", std::string("hostapd\0/nowhere.conf", 21));
    put(d + "/9/comm", "init\n");
    std::vector<std::string> hs = apd::hotspot_info(d);
    CHECK(hs.size() == 2);
    bool a = false, b = false;
    for (const std::string &h : hs) {
        a |= h == "wlan_bridge ssid BMW 12345 pass s3cret pass";
        b |= h.find("hostapd[77] hostapd /nowhere.conf: config not readable") == 0;
    }
    CHECK(a && b);
    CHECK(apd::hotspot_info(d + "/9") == std::vector<std::string>{"no hostapd running"});

    /* who is on the Wi-Fi, from the ARP table */
    put(d + "/arp", "IP address       HW type     Flags       HW address            Mask     Device\n"
                    "172.16.222.10    0x1         0x2         aa:bb:cc:dd:ee:ff     *        wlan_bridge\n"
                    "172.16.222.11    0x1         0x0         00:00:00:00:00:00     *        wlan_bridge\n"
                    "160.48.199.5     0x1         0x2         aa:bb:cc:dd:ee:01     *        vlan80\n"
                    "192.168.1.1      0x1         0x2         aa:bb:cc:dd:ee:02     *        wlan0\n");
    /* the head unit's sound: ALSA cards, playback devices, sound daemons */
    if (system(("mkdir -p " + d + "/asound " + d + "/500").c_str())) {}
    put(d + "/asound/cards", " 0 [mgu            ]: harman - MGU Audio\n                      MGU Audio at 0x0\n");
    put(d + "/asound/pcm", "00-00: tdm0 : tdm0 : playback 1 : capture 1\n00-01: mic : mic : capture 1\n");
    put(d + "/500/comm", "AudioManager\n");
    std::vector<std::string> au = apd::audio_info(d);
    bool card = false, pcm = false, proc = false;
    for (const std::string &x : au) {
        card |= x == "card 0 harman - MGU Audio";
        pcm |= x == "pcm 00-00 tdm0";
        proc |= x == "proc AudioManager[500]";
    }
    CHECK(card && pcm && proc && au.size() == 3);
    /* the firewall: two rules an interface, at the top, kept while they are */
    {
        std::string state = d + "/nft";
        put(state, "7\tiifname \"vlan80\" accept\n");
        setenv("FAKE_NFT_STATE", state.c_str(), 1);
        setenv("APD_NFT", "test/fake_nft.py", 1);
        apd::Ports ports;
        std::string r = apd::firewall_ensure("wlan_bridge,wlan0", ports);
        std::ifstream f(state);
        std::string all((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        CHECK(r == "added");
        CHECK(all.find("iifname \"wlan_bridge\" udp dport { 5353, 6000, 6001, 7011 }") != std::string::npos);
        CHECK(all.find("iifname \"wlan0\" tcp dport { 7000, 7100 }") != std::string::npos);
        CHECK(apd::firewall_ensure("wlan_bridge,wlan0", ports) == "kept");
        CHECK(apd::firewall_ensure("wlan_bridge", ports) == "added");
        apd::firewall_close();
        std::ifstream g(state);
        std::string left((std::istreambuf_iterator<char>(g)), std::istreambuf_iterator<char>());
        CHECK(left == "7\tiifname \"vlan80\" accept\n");
        unsetenv("APD_NFT");
    }
    std::vector<std::string> cl = apd::net_clients("wlan_bridge,wlan0", d + "/arp");
    CHECK(cl.size() == 2 && cl[0] == "wlan_bridge 172.16.222.10" && cl[1] == "wlan0 192.168.1.1");
}

int main()
{
    test_view();
    test_netif();
    test_atlas();
    test_video_out();
    test_status();
    test_targets();
    test_pipeline();
    if (failures) {
        fprintf(stderr, "unit_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("unit_test: ok\n");
    return 0;
}
