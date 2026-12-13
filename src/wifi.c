/* wifi.c - 802.11 frame parsing and injection helpers
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "wifi.h"
#include "common.h"

#include <arpa/inet.h>
#include <errno.h>
#include <linux/if_packet.h>
#include <linux/if_ether.h>
#include <net/if.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

void wifi_mac_str(const unsigned char m[6], char out[18])
{
    snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x",
             m[0], m[1], m[2], m[3], m[4], m[5]);
}

int wifi_mac_parse(const char *s, unsigned char out[6])
{
    unsigned v[6];
    if (!s || sscanf(s, "%x:%x:%x:%x:%x:%x",
                     &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6)
        return -1;
    for (int i = 0; i < 6; i++) out[i] = (unsigned char)v[i];
    return 0;
}

static int ie_encryption(const unsigned char *ies, size_t len, int privacy,
                         int *mfp, int *wps)
{
    unsigned long long enc = 0;
    int have_rsn = 0, have_wpa = 0;
    size_t i = 0;
    while (i + 2 <= len) {
        unsigned id = ies[i], l = ies[i + 1];
        if (i + 2 + l > len) break;
        const unsigned char *d = ies + i + 2;
        if (id == 221 && l >= 4) {
            if (!memcmp(d, "\x00\x50\xf2\x04", 4)) *wps = 1;
            if (!memcmp(d, "\x00\x50\xf2\x01", 4)) have_wpa = 1;
        } else if (id == 48 && l >= 2) {
            have_rsn = 1;
            /* RSN capabilities are the last two bytes */
            if (l >= 4) {
                unsigned cap = (unsigned)d[l - 2] | ((unsigned)d[l - 1] << 8);
                if (cap & 0x0080) *mfp = (cap & 0x0040) ? 2 : 1;
            }
            /* AKM suite list: version(2) group(4) pairwise_count(2) pairwise(4*n)
               akm_count(2) akm(4*n) */
            size_t off = 2;
            if (off + 4 > l) { i += 2 + l; continue; }
            off += 4;
            if (off + 2 > l) { i += 2 + l; continue; }
            unsigned pc = (unsigned)d[off] | ((unsigned)d[off+1] << 8);
            off += 2 + 4 * pc;
            if (off + 2 > l) { i += 2 + l; continue; }
            unsigned ac = (unsigned)d[off] | ((unsigned)d[off+1] << 8);
            off += 2;
            for (unsigned k = 0; k < ac && off + 4 <= l; k++, off += 4) {
                unsigned suite = ((unsigned)d[off+3]);
                if (suite == 1) enc |= WIFI_ENC_ENTERPRISE;
                else if (suite == 2) enc |= WIFI_ENC_PSK;
                else if (suite == 3) enc |= WIFI_ENC_ENTERPRISE;
                else if (suite == 4) enc |= WIFI_ENC_PSK;
                else if (suite == 5) enc |= WIFI_ENC_ENTERPRISE;
                else if (suite == 6) enc |= WIFI_ENC_PSK;
                if (suite == 8 || suite == 9 || suite == 11 || suite == 12)
                    enc |= WIFI_ENC_WPA3;
                else if (suite == 1 || suite == 2)
                    enc |= WIFI_ENC_WPA2;
            }
        }
        i += 2 + l;
    }
    if (have_wpa && !have_rsn) enc |= WIFI_ENC_WPA;
    if (have_rsn && !(enc & (WIFI_ENC_WPA3 | WIFI_ENC_WPA2))) enc |= WIFI_ENC_WPA2;
    if (!have_rsn && !have_wpa && privacy) enc = WIFI_ENC_WEP;
    return (int)enc;
}

int wifi_parse(const unsigned char *buf, size_t len, wifi_frame *f)
{
    memset(f, 0, sizeof(*f));
    if (len < 24) return -1;
    size_t off = 0;
    int signal = 0, channel = 0;
    if (len >= 4 && buf[0] == 0 && buf[1] == 0) {
        unsigned rl = (unsigned)buf[2] | ((unsigned)buf[3] << 8);
        if (rl < 8 || rl > len) return -1;
        f->has_radiotap = 1;
        size_t p = 4;
        uint32_t present = 0;
        if (p + 4 <= rl) {
            present = (uint32_t)buf[p] | ((uint32_t)buf[p+1] << 8) |
                      ((uint32_t)buf[p+2] << 16) | ((uint32_t)buf[p+3] << 24);
            p += 4;
        }
        if (present & 0x80000000u) { /* another present word */
            if (p + 4 <= rl) p += 4;
        }
        if (present & (1u << 0)) p = (p + 7) & ~(size_t)7, p += 8; /* TSFT */
        if (present & (1u << 1)) { if (p < rl) p += 1; }           /* flags */
        if (present & (1u << 2)) { if (p < rl) p += 1; }           /* rate */
        if (present & (1u << 3)) {                                  /* channel */
            p = (p + 1) & ~(size_t)1;
            if (p + 4 <= rl) {
                int freq = (int)((unsigned)buf[p] | ((unsigned)buf[p+1] << 8));
                if (freq >= 2412 && freq <= 2484) channel = (freq - 2407) / 5;
                else if (freq >= 5000 && freq <= 5900) channel = (freq - 5000) / 5;
                else channel = freq;
                p += 4;
            }
        }
        if (present & (1u << 4)) { p = (p + 1) & ~(size_t)1; if (p + 2 <= rl) p += 2; }
        if (present & (1u << 5)) { if (p < rl) { signal = (signed char)buf[p]; p++; } }
        if (present & (1u << 6)) { if (p < rl) p++; }
        if (present & (1u << 7)) { p = (p + 1) & ~(size_t)1; if (p + 2 <= rl) p += 2; }
        off = rl;
    }
    if (off + 24 > len) return -1;
    const unsigned char *h = buf + off;
    f->fc = (uint16_t)(h[0] | (h[1] << 8));
    f->type = (f->fc >> 2) & 3;
    f->subtype = (f->fc >> 4) & 15;
    memcpy(f->addr1, h + 4, 6);
    memcpy(f->addr2, h + 10, 6);
    memcpy(f->addr3, h + 16, 6);
    f->signal = signal;
    f->channel = channel;

    size_t hdr = 24;
    if ((f->fc & 0x0300) == 0x0300) hdr += 6;       /* four address */
    if (f->fc & 0x8000) hdr += 2;                   /* QoS */
    if (f->type == 0 && (f->subtype == 5 || f->subtype == 8)) hdr += 12; /* fixed fields */
    else if (f->type == 0 && (f->subtype == 0 || f->subtype == 2)) hdr += 4;
    else if (f->type == 0 && f->subtype == 11) hdr += 6;
    if (off + hdr > len) return -1;
    const unsigned char *ies = buf + off + hdr;
    size_t ies_len = len - off - hdr;
    if (f->type == 2) {
        /* data frame: look for LLC/SNAP EAPOL */
        if (ies_len >= 8 && ies[6] == 0x88 && ies[7] == 0x8e) f->has_eapol = 1;
        /* try to find EAPOL anywhere after header */
        for (size_t k = 0; k + 2 < ies_len && k < 32; k++)
            if (ies[k] == 0x88 && ies[k+1] == 0x8e) { f->has_eapol = 1; break; }
    }
    if (f->type == 0 && (f->subtype == 8 || f->subtype == 5 || f->subtype == 4 ||
                         f->subtype == 2 || f->subtype == 0 || f->subtype == 11)) {
        size_t i = 0;
        int privacy = 0;
        if (f->subtype == 8 || f->subtype == 5) {
            if (off + 34 + 2 <= len) {
                unsigned cap = (unsigned)buf[off + 34] | ((unsigned)buf[off + 35] << 8);
                privacy = (cap & 0x0010) != 0;
            }
        }
        f->privacy = privacy;
        while (i + 2 <= ies_len) {
            unsigned id = ies[i], l = ies[i + 1];
            if (i + 2 + l > ies_len) break;
            if (id == 0 && l <= 32) {
                f->ssid_len = (int)l;
                memcpy(f->ssid, ies + i + 2, l);
                f->ssid[l] = 0;
                f->has_ssid = 1;
                if (l == 0) f->hidden = 1;
            } else if (id == 3 && l >= 1) {
                if (!f->channel) f->channel = ies[i + 2];
            }
            i += 2 + l;
        }
        int wps = 0, mfp = 0;
        unsigned long long enc = (unsigned long long)ie_encryption(ies, ies_len, privacy, &mfp, &wps);
        f->encryption = enc;
        f->wps = wps;
        f->mfp = mfp;
        if (f->subtype == 4 && !f->has_ssid) f->hidden = 1;
    }
    f->valid = 1;
    return 0;
}

int wifi_open_monitor(const char *iface)
{
    int fd = socket(AF_PACKET, SOCK_RAW, htons(ETH_P_ALL));
    if (fd < 0) return -1;
    struct sockaddr_ll sa;
    memset(&sa, 0, sizeof(sa));
    sa.sll_family = AF_PACKET;
    sa.sll_protocol = htons(ETH_P_ALL);
    sa.sll_ifindex = (int)if_nametoindex(iface);
    if (!sa.sll_ifindex) { close(fd); return -1; }
    if (bind(fd, (struct sockaddr *)&sa, sizeof(sa))) { close(fd); return -1; }
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &one, sizeof(one));
    struct timeval tv = {0, 250000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    return fd;
}

int wifi_set_channel(const char *iface, int chan)
{
    char *cmd = xasprintf("iw dev %s set channel %d >/dev/null 2>&1", iface, chan);
    int rc = run_shell_quiet(cmd);
    free(cmd);
    return rc;
}

static int g_inject_channel = 1;

int wifi_inject(int fd, const unsigned char *frame, size_t len)
{
    return wifi_inject_chan(fd, frame, len, g_inject_channel);
}

int wifi_inject_chan(int fd, const unsigned char *frame, size_t len, int channel)
{
    if (channel > 0) g_inject_channel = channel;
    int freq, flags;
    if (channel >= 1 && channel <= 14) {
        freq = 2407 + channel * 5;
        flags = 0x00a0; /* CCK + 2GHz */
    } else {
        freq = 5000 + channel * 5;
        flags = 0x00b0; /* OFDM + 5GHz */
    }
    unsigned char radiotap[14] = {
        0, 0, 14, 0,          /* version, pad, length */
        0x0e, 0, 0, 0,        /* present: FLAGS | RATE | CHANNEL */
        0x00,                 /* flags */
        0x02,                 /* 1 Mbps */
        0, 0, 0, 0            /* channel: freq (u16), flags (u16) */
    };
    radiotap[10] = (unsigned char)(freq & 0xff);
    radiotap[11] = (unsigned char)(freq >> 8);
    radiotap[12] = (unsigned char)(flags & 0xff);
    radiotap[13] = (unsigned char)(flags >> 8);
    unsigned char buf[1024];
    if (len + sizeof(radiotap) > sizeof(buf)) return -1;
    memcpy(buf, radiotap, sizeof(radiotap));
    memcpy(buf + sizeof(radiotap), frame, len);
    if (send(fd, buf, len + sizeof(radiotap), 0) < 0) return -1;
    return 0;
}

static size_t put_ie(unsigned char *p, unsigned id, const void *data, size_t len)
{
    p[0] = (unsigned char)id;
    p[1] = (unsigned char)len;
    memcpy(p + 2, data, len);
    return len + 2;
}

size_t wifi_build_beacon(unsigned char *b, const unsigned char bssid[6],
                         const char *ssid, int channel)
{
    size_t n = 0;
    memset(b, 0, 128);
    b[0] = 0x80;
    b[1] = 0x00;
    memset(b + 4, 0xff, 6);
    memcpy(b + 10, bssid, 6);
    memcpy(b + 16, bssid, 6);
    b[22] = 0;
    n = 24;
    memset(b + n, 0, 8);
    n += 8;
    uint16_t interval = 100;
    memcpy(b + n, &interval, 2); n += 2;
    b[n++] = 0x01; b[n++] = 0x04; /* ESS + short slot (open) */
    size_t sl = strlen(ssid ? ssid : "");
    if (sl > 32) sl = 32;
    n += put_ie(b + n, 0, ssid ? ssid : "", sl);
    static const unsigned char rates[] = {0x82, 0x84, 0x8b, 0x96};
    n += put_ie(b + n, 1, rates, sizeof(rates));
    unsigned char ds = (unsigned char)channel;
    n += put_ie(b + n, 3, &ds, 1);
    return n;
}

size_t wifi_build_probe_resp(unsigned char *b, const unsigned char dst[6],
                             const unsigned char bssid[6], const char *ssid,
                             int channel)
{
    size_t n = 0;
    memset(b, 0, 192);
    b[0] = 0x50;
    b[1] = 0x00;
    memcpy(b + 4, dst, 6);
    memcpy(b + 10, bssid, 6);
    memcpy(b + 16, bssid, 6);
    n = 24;
    memset(b + n, 0, 8);
    n += 8;
    uint16_t interval = 100;
    memcpy(b + n, &interval, 2); n += 2;
    b[n++] = 0x01; b[n++] = 0x04;
    size_t sl = strlen(ssid ? ssid : "");
    if (sl > 32) sl = 32;
    n += put_ie(b + n, 0, ssid ? ssid : "", sl);
    static const unsigned char rates[] = {0x82, 0x84, 0x8b, 0x96};
    n += put_ie(b + n, 1, rates, sizeof(rates));
    unsigned char ds = (unsigned char)channel;
    n += put_ie(b + n, 3, &ds, 1);
    return n;
}

size_t wifi_build_deauth(unsigned char *b, const unsigned char dst[6],
                         const unsigned char bssid[6], int reason)
{
    memset(b, 0, 26);
    b[0] = 0xc0;
    b[1] = 0x00;
    memcpy(b + 4, dst, 6);
    memcpy(b + 10, bssid, 6);
    memcpy(b + 16, bssid, 6);
    b[24] = (unsigned char)reason;
    b[25] = 0;
    return 26;
}
