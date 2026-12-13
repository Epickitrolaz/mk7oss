/* wifi.h - 802.11 frame parsing and injection helpers
 * SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef MK7_WIFI_H
#define MK7_WIFI_H

#include <stddef.h>
#include <stdint.h>

#define WIFI_ENC_OPEN 0u
#define WIFI_ENC_WEP  2u
#define WIFI_ENC_WPA  4u
#define WIFI_ENC_WPA2 8u
#define WIFI_ENC_WPA3 16u
#define WIFI_ENC_PSK        (1ull << 34)
#define WIFI_ENC_ENTERPRISE (1ull << 33)

typedef struct {
    int valid;
    int has_radiotap;
    int signal;           /* dBm */
    int channel;
    int type, subtype;
    uint16_t fc;
    unsigned char addr1[6];
    unsigned char addr2[6];
    unsigned char addr3[6];
    int has_ssid;
    char ssid[33];
    int ssid_len;
    int hidden;
    unsigned long long encryption;
    int wps;
    int mfp;
    int privacy;
    int has_eapol;
} wifi_frame;

int  wifi_parse(const unsigned char *buf, size_t len, wifi_frame *f);
int  wifi_open_monitor(const char *iface);
int  wifi_set_channel(const char *iface, int chan);
int  wifi_inject(int fd, const unsigned char *frame, size_t len);
int  wifi_inject_chan(int fd, const unsigned char *frame, size_t len, int channel);
void wifi_mac_str(const unsigned char m[6], char out[18]);
int  wifi_mac_parse(const char *s, unsigned char out[6]);

size_t wifi_build_beacon(unsigned char *buf, const unsigned char bssid[6],
                         const char *ssid, int channel);
size_t wifi_build_probe_resp(unsigned char *buf, const unsigned char dst[6],
                             const unsigned char bssid[6], const char *ssid,
                             int channel);
size_t wifi_build_deauth(unsigned char *buf, const unsigned char dst[6],
                         const unsigned char bssid[6], int reason);

#endif
