// SPDX-License-Identifier: GPL-3.0-or-later
#include "receiver.h"

#include <arpa/inet.h>
#include <stdlib.h>
#include <string.h>

#include "log.h"
#include "netif.h"

extern "C" {
#include "dnssd.h"
#include "logger.h"
#include "raop.h"
#include "stream.h"
void mdnsd_stats(char *buf, size_t len);
}

namespace apd {

static Receiver *self(void *cls) { return static_cast<Receiver *>(cls); }

extern "C" {
static void c_conn_init(void *cls) { self(cls)->cb_conn_init(); }
static void c_conn_destroy(void *cls) { self(cls)->cb_conn_destroy(); }
static void c_conn_reset(void *cls, int reason) { self(cls)->cb_conn_reset(reason); }
static void c_conn_feedback(void *cls) { self(cls)->cb_feedback(); }
static void c_report_client(void *cls, char *deviceid, char *model, char *name, bool *admit)
{
    self(cls)->cb_client(deviceid, model, name);
    *admit = true;
}
static void c_video_process(void *cls, raop_ntp_t *, video_decode_struct *d)
{
    if (d && d->data && d->data_len > 0 && !d->is_h265) self(cls)->cb_video(d->data, d->data_len);
}
static int c_codec_and_size(void *, video_codec_t codec, unsigned short ws, unsigned short hs, unsigned short,
                            unsigned short, unsigned short w, unsigned short h)
{
    cld::log('I', "receiver: stream %s %ux%u (source %ux%u)", codec == VIDEO_CODEC_H265 ? "H.265" : "H.264", w, h,
             ws, hs);
    return codec == VIDEO_CODEC_H265 ? -1 : 0;   // H.265 is not advertised; refuse it if it comes
}
static void c_mirror_running(void *cls, bool on) { self(cls)->cb_mirroring(on); }
static void c_video_reset(void *cls, reset_type_t) { self(cls)->cb_video_end(); }
static void c_video_flush(void *) {}
static void c_video_pause(void *) {}
static void c_video_resume(void *) {}
static void c_audio_process(void *, raop_ntp_t *, audio_decode_struct *) {}
static void c_audio_flush(void *) {}
static double c_audio_client_volume(void *) { return 0.0; }
static void c_audio_volume(void *, float) {}
static void c_audio_format(void *, unsigned char *, unsigned short *, bool *, bool *, uint64_t *) {}
static void c_audio_metadata(void *, const void *, int) {}
static void c_audio_coverart(void *, const void *, int) {}
static void c_audio_stop_coverart(void *) {}
static void c_audio_progress(void *, uint32_t *, uint32_t *, uint32_t *) {}
static void c_display_pin(void *, char *) {}
static void c_register_client(void *, const char *, const char *, const char *) {}
static bool c_check_register(void *, const char *) { return true; }
static const char *c_passwd(void *, int *len)
{
    *len = 0;   // no authentication
    return NULL;
}
static void c_export_dacp(void *, const char *, const char *) {}
static void c_get_custom_profile(void *, const char **p) { *p = NULL; }
static void c_on_video_play(void *, const char *, const float) {}
static void c_on_video_scrub(void *, const float) {}
static void c_on_video_rate(void *, const float) {}
static void c_on_video_stop(void *) {}
static float c_on_playlist_remove(void *) { return 0.0f; }
static void c_on_playback_info(void *, playback_info_t *) {}
static void c_log(void *, int level, const char *msg)
{
    char l = level <= LOGGER_ERR ? 'E' : level == LOGGER_WARNING ? 'W' : level == LOGGER_INFO ? 'I' : 'D';
    if (l == 'D' && !cld::log_verbose) return;
    cld::log(l, "uxplay: %s", msg);
}
}

bool Receiver::start(const Options &o, std::string *err)
{
    stop();
    detail_.clear();
    conns_ = 0;
    missed_ = 0;
    reset_ = false;
    mirroring_ = false;
    {
        std::lock_guard<std::mutex> l(mu_);
        device_.clear();
        model_.clear();
    }

    /* the interface mDNS answers on: lib/mdnsd reads MDNSD_IPV4 (our patch,
     * third_party/uxplay/PATCHES.md) in place of the default route's */
    if (!o.mdns_ips.empty()) {
        setenv("MDNSD_IPV4", o.mdns_ips.c_str(), 1);
    } else if (o.mdns_addr) {
        char ip[INET_ADDRSTRLEN];
        inet_ntop(AF_INET, &o.mdns_addr, ip, sizeof ip);
        setenv("MDNSD_IPV4", ip, 1);
    } else {
        unsetenv("MDNSD_IPV4");
    }

    int derr = 0;
    dnssd_ = dnssd_init(o.name.c_str(), (int)o.name.size(), o.hw_addr.data(), (int)o.hw_addr.size(), 0, &derr);
    if (!dnssd_ || derr) {
        *err = "mDNS failed";
        detail_ = "dnssd_init error " + std::to_string(derr);
        cld::log('E', "receiver: %s", detail_.c_str());
        dnssd_ = nullptr;
        return false;
    }
    /* uxplay.cpp's start_dnssd feature bits, with its defaults: no HLS
     * (0, 4), no H.265 (42), legacy pairing (27) */
    static const int on_bits[] = {1, 2, 5, 6, 7, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 25, 27, 28, 30};
    static const int off_bits[] = {0, 3, 4, 8, 23, 24, 26, 29, 31, 42};
    for (int b : on_bits) dnssd_set_airplay_features(dnssd_, b, 1);
    for (int b : off_bits) dnssd_set_airplay_features(dnssd_, b, 0);

    raop_callbacks_t cbs;
    memset(&cbs, 0, sizeof cbs);
    cbs.cls = this;
    cbs.conn_init = c_conn_init;
    cbs.conn_destroy = c_conn_destroy;
    cbs.conn_reset = c_conn_reset;
    cbs.conn_feedback = c_conn_feedback;
    cbs.audio_process = c_audio_process;
    cbs.video_process = c_video_process;
    cbs.audio_flush = c_audio_flush;
    cbs.video_flush = c_video_flush;
    cbs.video_pause = c_video_pause;
    cbs.video_resume = c_video_resume;
    cbs.audio_set_client_volume = c_audio_client_volume;
    cbs.audio_set_volume = c_audio_volume;
    cbs.audio_get_format = c_audio_format;
    cbs.audio_set_metadata = c_audio_metadata;
    cbs.audio_set_coverart = c_audio_coverart;
    cbs.audio_stop_coverart_rendering = c_audio_stop_coverart;
    cbs.audio_set_progress = c_audio_progress;
    cbs.report_client_request = c_report_client;
    cbs.display_pin = c_display_pin;
    cbs.register_client = c_register_client;
    cbs.check_register = c_check_register;
    cbs.passwd = c_passwd;
    cbs.export_dacp = c_export_dacp;
    cbs.video_reset = c_video_reset;
    cbs.video_set_codec_and_size = c_codec_and_size;
    cbs.get_custom_profile = c_get_custom_profile;
    cbs.mirror_video_running = c_mirror_running;
    cbs.on_video_play = c_on_video_play;
    cbs.on_video_scrub = c_on_video_scrub;
    cbs.on_video_rate = c_on_video_rate;
    cbs.on_video_stop = c_on_video_stop;
    cbs.on_video_playlist_remove = c_on_playlist_remove;
    cbs.on_video_acquire_playback_info = c_on_playback_info;

    raop_ = raop_init(&cbs);
    if (!raop_) {
        *err = "AirPlay server failed";
        detail_ = "raop_init failed";
        cld::log('E', "receiver: %s", detail_.c_str());
        stop();
        return false;
    }
    raop_set_log_callback(raop_, c_log, this);
    raop_set_log_level(raop_, cld::log_verbose ? LOGGER_DEBUG : LOGGER_INFO);
    char mac[18];
    snprintf(mac, sizeof mac, "%02x:%02x:%02x:%02x:%02x:%02x", (uint8_t)o.hw_addr[0], (uint8_t)o.hw_addr[1],
             (uint8_t)o.hw_addr[2], (uint8_t)o.hw_addr[3], (uint8_t)o.hw_addr[4], (uint8_t)o.hw_addr[5]);
    if (raop_init2(raop_, 1, mac, o.keyfile.c_str())) {
        /* raop_init2 failing leaves raop_ to be freed, not destroyed (uxplay.cpp) */
        free(raop_);
        raop_ = nullptr;
        *err = "AirPlay server failed";
        detail_ = "raop_init2 failed (key " + (o.keyfile.empty() ? std::string("in memory") : o.keyfile) + ")";
        cld::log('E', "receiver: %s", detail_.c_str());
        stop();
        return false;
    }
    raop_set_plist(raop_, "width", (int)o.width);
    raop_set_plist(raop_, "height", (int)o.height);
    raop_set_plist(raop_, "refreshRate", 60);
    raop_set_plist(raop_, "maxFPS", (int)o.fps);
    raop_set_plist(raop_, "overscanned", 0);
    unsigned short tcp[3] = {o.ports.tcp_mirror, o.ports.tcp_main, 0};
    unsigned short udp[3] = {o.ports.udp[0], o.ports.udp[1], o.ports.udp[2]};
    raop_set_tcp_ports(raop_, tcp);
    raop_set_udp_ports(raop_, udp);
    unsigned short port = raop_get_port(raop_);
    int hr = raop_start_httpd(raop_, &port);
    if (hr < 0) {
        std::string who = port_users(true, port);
        *err = who.empty() ? "AirPlay server failed" : "AirPlay port in use";
        detail_ = "listen on tcp " + std::to_string(port) + " failed (" + std::to_string(hr) + ")" +
                  (who.empty() ? "" : ", held by " + who);
        cld::log('E', "receiver: %s", detail_.c_str());
        stop();
        return false;
    }
    raop_set_port(raop_, port);
    raop_set_dnssd(raop_, dnssd_);
    int e1 = dnssd_register_raop(dnssd_, port);
    int e2 = dnssd_register_airplay(dnssd_, port);
    if (e1 || e2) {
        *err = "mDNS failed";
        std::string who = port_users(false, 5353);
        detail_ = "dnssd_register raop " + std::to_string(e1) + " airplay " + std::to_string(e2) +
                  (who.empty() ? "" : ", udp 5353 held by " + who);
        cld::log('E', "receiver: %s", detail_.c_str());
        stop();
        return false;
    }
    cld::log('I', "receiver: \"%s\" on %s, features 0x%llx", o.name.c_str(), o.ports.text().c_str(),
             (unsigned long long)dnssd_get_airplay_features(dnssd_));
    return true;
}

void Receiver::stop()
{
    if (raop_) {
        raop_destroy(raop_);   // stops httpd and its connections
        raop_ = nullptr;
    }
    if (dnssd_) {
        dnssd_unregister_raop(dnssd_);
        dnssd_unregister_airplay(dnssd_);
        dnssd_destroy(dnssd_);
        dnssd_ = nullptr;
    }
    if (mirroring_.exchange(false) && on_video_end) on_video_end();
    conns_ = 0;
}

bool Receiver::tick()
{
    if (reset_.exchange(false)) return true;
    if (conns_.load() > 0 && mirroring_.load()) {
        int m = ++missed_;
        if (m == 4) cld::log('W', "receiver: %d s without the phone's feedback", m);
        if (m > kFeedbackLimit) {
            cld::log('W', "receiver: no feedback for %d s, dropping the connection", m);
            return true;
        }
    } else {
        missed_ = 0;
    }
    return false;
}

void Receiver::cb_conn_destroy()
{
    int n = --conns_;
    if (n < 0) conns_ = n = 0;
    if (n == 0) {
        std::lock_guard<std::mutex> l(mu_);
        device_.clear();
        model_.clear();
    }
}

void Receiver::cb_conn_reset(int reason)
{
    cld::log('W', "receiver: connection reset (%d)", reason);
    reset_ = true;
}

void Receiver::cb_client(const char *deviceid, const char *model, const char *name)
{
    cld::log('I', "receiver: connection from \"%s\" (%s)", name ? name : "?", model ? model : "?");
    (void)deviceid;
    std::lock_guard<std::mutex> l(mu_);
    device_ = name ? name : "";
    model_ = model ? model : "";
}

void Receiver::cb_video(const uint8_t *data, int len)
{
    mirroring_ = true;
    /* the library marks data that failed to decrypt with a first byte of 1 */
    if (len < 5 || data[0] != 0) return;
    if (on_video) on_video(data, (size_t)len);
}

void Receiver::cb_video_end()
{
    if (on_video_end) on_video_end();
}

std::string Receiver::device() const
{
    std::lock_guard<std::mutex> l(mu_);
    return device_;
}

std::string Receiver::model() const
{
    std::lock_guard<std::mutex> l(mu_);
    return model_;
}

}  // namespace apd

namespace apd {
std::string Receiver::mdns_stats()
{
    char b[512];
    mdnsd_stats(b, sizeof b);
    return b;
}
}  // namespace apd
