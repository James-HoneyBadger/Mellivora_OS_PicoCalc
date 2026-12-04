/*
 * netapps.c — Network utilities and programs for Mellivora OS PicoCalc
 *
 * Only compiled when PICO_CYW43_SUPPORTED is defined (Pico 2W).
 * All commands are prefixed net_app_ and registered in the main dispatch.
 */

#ifdef PICO_CYW43_SUPPORTED

#include "net.h"
#include "syscall.h"
#include "lcd.h"
#include "kbd.h"
#include "credential_vault.h"
#include "mbedtls/platform_util.h"
#include "hardware/watchdog.h"

#include "pico/stdlib.h"
#include "pico/error.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>

/* Saved WiFi credentials for reconnect */
static char _wifi_ssid[33]  = "";


/* Multi-AP saved-network store. Each entry is "SSID\tPASS\n".
 * Persisted to /WIFI.CFG. Boot-time auto-connect tries each in order. */
#define WIFI_AP_MAX 4
typedef struct {
    char ssid[33];
    char pass[65];
    bool used;
} _wifi_ap_t;
static _wifi_ap_t _wifi_aps[WIFI_AP_MAX];

#define WIFI_CFG_FILE "/WIFI.CFG"

/* Forward — defined in fat.h */
#include "fat.h"

static bool _wifi_ap_save(void) {
    return credential_vault_save(_wifi_aps, sizeof _wifi_aps);
}

static void _wifi_ap_load(void) {
    int rc = credential_vault_load(_wifi_aps, sizeof _wifi_aps);
    if (rc < 0) { sys_print("WiFi vault unavailable or invalid.\n"); return; }
    if (rc == 0) {
        for (int i=0;i<WIFI_AP_MAX;i++) {
            _wifi_aps[i].ssid[32]=0; _wifi_aps[i].pass[64]=0;
        }
        fat_file_t old;
        if (fat_open(WIFI_CFG_FILE,&old)==FAT_OK && fat_unlink(WIFI_CFG_FILE)!=FAT_OK)
            sys_print("Warning: legacy WiFi file could not be removed.\n");
        return;
    }
    fat_file_t f;
    if (fat_open(WIFI_CFG_FILE, &f) != FAT_OK) return;
    char buf[(33 + 65 + 4) * WIFI_AP_MAX + 4] = {0};
    if(f.size >= sizeof buf) { sys_print("Invalid legacy WiFi file.\n"); return; }
    int32_t got = fat_read(&f, buf, sizeof buf - 1);
    if (got <= 0 || (uint32_t)got != f.size) goto cleanup;
    int idx = 0;
    char *line = buf;
    while (line && *line && idx < WIFI_AP_MAX) {
        char *nl = strchr(line, '\n');
        if (nl) *nl = 0;
        char *tab = strchr(line, '\t');
        if (tab) {
            *tab = 0;
            snprintf(_wifi_aps[idx].ssid, sizeof _wifi_aps[idx].ssid, "%.32s", line);
            snprintf(_wifi_aps[idx].pass, sizeof _wifi_aps[idx].pass, "%.64s", tab+1);
            _wifi_aps[idx++].used = true;
        }
        line = nl ? nl+1 : NULL;
    }
    if (idx && _wifi_ap_save()) {
        if (fat_unlink(WIFI_CFG_FILE)==FAT_OK)
            sys_print("WiFi credentials migrated to onboard vault.\n");
        else sys_print("Warning: legacy WiFi file could not be removed.\n");
    } else {
        mbedtls_platform_zeroize(_wifi_aps,sizeof _wifi_aps);
        sys_print("WiFi vault migration failed; legacy file retained.\n");
    }
cleanup:
    mbedtls_platform_zeroize(buf,sizeof buf);
}

static bool _wifi_ap_remember(const char *ssid, const char *pass) {
    if (!ssid || !*ssid) return false;
    /* If already present, move to front (LRU). */
    int found = -1;
    for (int i = 0; i < WIFI_AP_MAX; i++) {
        if (_wifi_aps[i].used && strcmp(_wifi_aps[i].ssid, ssid) == 0) {
            found = i; break;
        }
    }
    _wifi_ap_t entry;
    memset(&entry, 0, sizeof entry);
    snprintf(entry.ssid, sizeof entry.ssid, "%s", ssid);
    snprintf(entry.pass, sizeof entry.pass, "%s", pass ? pass : "");
    entry.used = true;

    if (found > 0) {
        /* Shift down */
        for (int i = found; i > 0; i--) _wifi_aps[i] = _wifi_aps[i-1];
        _wifi_aps[0] = entry;
    } else if (found < 0) {
        /* Push to front, drop oldest */
        for (int i = WIFI_AP_MAX - 1; i > 0; i--) _wifi_aps[i] = _wifi_aps[i-1];
        _wifi_aps[0] = entry;
    } else {
        _wifi_aps[0] = entry;
    }
    mbedtls_platform_zeroize(&entry,sizeof entry);
    return _wifi_ap_save();
}

/* Public: try to connect to any saved AP (returns 0 on success). */
int net_app_wifi_autoconnect(void) {
    static bool loaded = false;
    if (!loaded) { _wifi_ap_load(); loaded = true; }
    bool any = false;
    for (int i=0;i<WIFI_AP_MAX;i++) if (_wifi_aps[i].used) any=true;
    if (!any) return -1;
    if (net_is_connected()) return 0;
    if (net_init() < 0) { sys_print("WiFi: initialization failed.\n"); return -1; }
    bool rejected[WIFI_AP_MAX]={0};
    for (int attempt=0;attempt<3;attempt++) {
        bool tried=false;
        for (int i=0;i<WIFI_AP_MAX;i++) {
            if (!_wifi_aps[i].used || rejected[i]) continue;
            tried=true;
            char msg[96];
            snprintf(msg,sizeof msg,"WiFi: %.32s (attempt %d/3)\n",_wifi_aps[i].ssid,attempt+1);
            sys_print(msg);
            watchdog_update();
            int rc=net_wifi_connect(_wifi_aps[i].ssid,
                                    _wifi_aps[i].pass[0] ? _wifi_aps[i].pass : NULL,30000);
            if (rc==0 && net_is_connected()) {
                snprintf(_wifi_ssid,sizeof _wifi_ssid,"%.32s",_wifi_aps[i].ssid);
                return 0;
            }
            if (rc==PICO_ERROR_BADAUTH) rejected[i]=true;
            snprintf(msg,sizeof msg,"WiFi: %s (rc=%d)\n",
                     rc==PICO_ERROR_BADAUTH?"authentication rejected":
                     rc==PICO_ERROR_TIMEOUT?"association/DHCP timed out":"connection failed",rc);
            sys_print(msg);
            net_wifi_disconnect();
            for(int j=0;j<40;j++){watchdog_update();net_poll();sleep_ms(50);}
        }
        if(!tried) break;
    }
    return -1;
}

/* ============================================================
 * Helper: read a line from keyboard (blocking, with echo)
 * ============================================================ */
static int _net_readline(const char *prompt, char *buf, int cap, bool hide) {
    sys_print(prompt);
    int idx = 0;
    while (idx < cap - 1) {
        watchdog_update();
        /* Accept the USB console as well as the keypad so credentials can be
         * pasted from a terminal when the keypad layout is in doubt. Edits are
         * still echoed as '*' with hide=true. */
        int ch = getchar_timeout_us(0);
        if (ch < 0) ch = kbd_getc();
        if (ch < 0) { sleep_ms(5); continue; }
        if (ch == '\r' || ch == '\n') break;
        if (ch == 8 || ch == 127) {
            if (idx > 0) { idx--; sys_putchar(8); sys_putchar(' '); sys_putchar(8); }
            continue;
        }
        if (ch == 0x03) return -1; /* Ctrl+C */
        buf[idx++] = (char)ch;
        sys_putchar(hide ? '*' : (char)ch);
    }
    buf[idx] = '\0';
    sys_putchar('\n');
    return idx;
}

/* ============================================================
 * wifi — connect, disconnect, scan, status
 * ============================================================ */
static void _scan_print_cb(const char *ssid, int rssi, int auth, void *ctx) {
    (void)ctx;
    const char *astr = "OPEN";
    if (auth == 2) astr = "WPA";
    if (auth == 3) astr = "WPA2";
    char line[64];
    snprintf(line, sizeof line, "  %-24s %4d dBm  %s", ssid, rssi, astr);
    sys_print(line);
    sys_putchar('\n');
}

void net_app_wifi(const char *arg) {
    if (!arg || !*arg) {
        /* Show status */
        if (net_is_connected()) {
            net_ifinfo_t info;
            net_get_ifinfo(&info);
            char ip[16];
            net_ip_to_str(info.ip, ip, sizeof ip);
            char line[80];
            snprintf(line, sizeof line, "Connected to: %s  IP: %s", _wifi_ssid, ip);
            sys_print(line);
            sys_putchar('\n');
        } else {
            sys_print("WiFi: not connected\n");
        }
        sys_print("Usage: wifi connect|reconnect|once|disconnect|scan|status|saved|forget|vault-reset\n");
        sys_print("  Credentials saved in onboard encrypted vault.\n");
        return;
    }

    if (!strcmp(arg, "scan")) {
        sys_print("Scanning WiFi networks...\n");
        if (net_init() < 0) { sys_print("WiFi init failed\n"); return; }
        net_wifi_scan(_scan_print_cb, NULL);
        return;
    }

    if (!strcmp(arg,"reconnect")) {
        if (net_app_wifi_autoconnect()==0) {
            net_ifinfo_t info;
            char ip[16];
            if(net_get_ifinfo(&info)==0) {
                net_ip_to_str(info.ip,ip,sizeof ip);
                sys_print("WiFi connected. IP: ");sys_print(ip);sys_putchar(10);
            } else sys_print("WiFi connected.\n");
        } else sys_print("WiFi: no saved network reachable.\n");
        return;
    }

    if (!strcmp(arg, "disconnect")) {
        net_wifi_disconnect();
        sys_print("WiFi disconnected\n");
        return;
    }

    if (!strncmp(arg, "forget", 6)) {
        const char *rest = arg + 6;
        while (*rest == ' ') rest++;
        if (!*rest) {
            sys_print("Usage: wifi forget <SSID>\n");
            return;
        }
        bool found = false;
        for (int i = 0; i < WIFI_AP_MAX; i++) {
            if (_wifi_aps[i].used && strcmp(_wifi_aps[i].ssid, rest) == 0) {
                mbedtls_platform_zeroize(&_wifi_aps[i],sizeof _wifi_aps[i]);
                found = true;
            }
        }
        if (found) { sys_print(_wifi_ap_save() ? "Forgotten.\n" : "Vault write failed; forget not persisted.\n"); }
        else sys_print("wifi: SSID not in saved list\n");
        return;
    }

    if (!strcmp(arg, "saved")) {
        bool any = false;
        for (int i = 0; i < WIFI_AP_MAX; i++) {
            if (!_wifi_aps[i].used) continue;
            char line[80];
            snprintf(line, sizeof line, "  %d. %.40s", i + 1, _wifi_aps[i].ssid);
            sys_print(line); sys_putchar('\n');
            any = true;
        }
        if (!any) sys_print("  (no saved networks)\n");
        return;
    }

    if (!strcmp(arg, "status")) {
        if (net_is_connected()) {
            net_ifinfo_t info;
            net_get_ifinfo(&info);
            char ip[16], gw[16], nm[16], dns[16];
            net_ip_to_str(info.ip, ip, sizeof ip);
            net_ip_to_str(info.gateway, gw, sizeof gw);
            net_ip_to_str(info.netmask, nm, sizeof nm);
            net_ip_to_str(info.dns, dns, sizeof dns);
            char line[80];
            snprintf(line, sizeof line, "SSID:    %s", _wifi_ssid);
            sys_print(line); sys_putchar('\n');
            snprintf(line, sizeof line, "IP:      %s", ip);
            sys_print(line); sys_putchar('\n');
            snprintf(line, sizeof line, "Netmask: %s", nm);
            sys_print(line); sys_putchar('\n');
            snprintf(line, sizeof line, "Gateway: %s", gw);
            sys_print(line); sys_putchar('\n');
            snprintf(line, sizeof line, "DNS:     %s", dns);
            sys_print(line); sys_putchar('\n');
        } else {
            sys_print("WiFi: not connected\n");
        }
        return;
    }

    if (!strcmp(arg,"vault-reset")) {
        char confirm[12]={0};
        if (_net_readline("Type ERASE to destroy saved WiFi credentials: ",confirm,sizeof confirm,false)<0 || strcmp(confirm,"ERASE")) return;
        if (credential_vault_reset()) {
            mbedtls_platform_zeroize(_wifi_aps,sizeof _wifi_aps);
            (void)fat_unlink(WIFI_CFG_FILE);
            sys_print("Onboard WiFi vault erased.\n");
        } else sys_print("Vault erase failed.\n");
        return;
    }
    if (!strcmp(arg,"connect") || !strcmp(arg,"once")) {
        bool remember = !strcmp(arg,"connect");
        char ssid[33] = "", pass[65] = "";
        if (_net_readline("SSID: ",ssid,sizeof ssid,false)<0 ||
            _net_readline("Password: ",pass,sizeof pass,true)<0) {
            mbedtls_platform_zeroize(pass,sizeof pass); return;
        }

        sys_print("Connecting to ");
        sys_print(ssid);
        sys_print("...\n");

        if (net_init() < 0) { sys_print("WiFi init failed\n"); mbedtls_platform_zeroize(pass,sizeof pass); return; }
        int rc = net_wifi_connect(ssid, pass[0] ? pass : NULL, 30000);
        if (rc == 0) {
            strncpy(_wifi_ssid, ssid, sizeof _wifi_ssid - 1);
            _wifi_ssid[sizeof _wifi_ssid - 1] = '\0';
            bool saved = remember && _wifi_ap_remember(ssid, pass);
            net_ifinfo_t info;
            net_get_ifinfo(&info);
            char ip[16], gw[16];
            net_ip_to_str(info.ip, ip, sizeof ip);
            net_ip_to_str(info.gateway, gw, sizeof gw);
            sys_print("Connected! IP: ");
            sys_print(ip);
            sys_print("  Gateway: ");
            sys_print(gw);
            sys_putchar('\n');
            sys_print(!remember ? "Credentials not saved.\n" : saved ? "Credentials saved to onboard vault.\n" : "Vault write failed; credentials not persisted.\n");
        } else {
            const char *why = "generic";
            if (rc == PICO_ERROR_BADAUTH)          why = "bad auth";
            else if (rc == PICO_ERROR_CONNECT_FAILED) why = "connect failed";
            else if (rc == PICO_ERROR_TIMEOUT)     why = "timeout";
            char detail[80];
            snprintf(detail, sizeof detail, "Connection failed: %s (SDK rc=%d)\n",
                     why, rc);
            sys_print(detail);
        }
        mbedtls_platform_zeroize(pass,sizeof pass);
        return;
    }

    sys_print("wifi: unknown subcommand\n");
    sys_print("Usage: wifi connect|reconnect|once|disconnect|scan|status|saved|forget|vault-reset\n");
}

/* ============================================================
 * ping — ICMP echo
 * ============================================================ */
void net_app_ping(const char *arg) {
    if (!arg || !*arg) {
        sys_print("Usage: ping <host> [count]\n");
        return;
    }
    if (!net_is_connected()) {
        sys_print("ping: not connected to WiFi\n");
        return;
    }

    char host[128] = "";
    int count = 4;
    const char *sp = strchr(arg, ' ');
    if (sp) {
        size_t hlen = (size_t)(sp - arg);
        if (hlen > 127) hlen = 127;
        memcpy(host, arg, hlen);
        host[hlen] = '\0';
        count = atoi(sp + 1);
        if (count < 1) count = 1;
        if (count > 20) count = 20;
    } else {
        strncpy(host, arg, 127);
        host[127] = '\0';
    }

    sys_print("Resolving ");
    sys_print(host);
    sys_print("...\n");

    uint32_t ip;
    if (net_dns_resolve(host, &ip, 5000) < 0) {
        sys_print("ping: DNS resolution failed\n");
        return;
    }

    char ipstr[16];
    net_ip_to_str(ip, ipstr, sizeof ipstr);
    char line[80];
    snprintf(line, sizeof line, "PING %s (%s): %d packets", host, ipstr, count);
    sys_print(line);
    sys_putchar('\n');

    int ok = net_ping(ip, count, 3000);
    snprintf(line, sizeof line, "%d/%d packets received", ok, count);
    sys_print(line);
    sys_putchar('\n');
}

/* ============================================================
 * ifconfig — show network interface info
 * ============================================================ */
void net_app_ifconfig(const char *arg) {
    (void)arg;
    if (!net_is_connected()) {
        sys_print("wlan0: DOWN\n");
        return;
    }
    net_ifinfo_t info;
    net_get_ifinfo(&info);
    char ip[16], gw[16], nm[16], dns[16];
    net_ip_to_str(info.ip, ip, sizeof ip);
    net_ip_to_str(info.gateway, gw, sizeof gw);
    net_ip_to_str(info.netmask, nm, sizeof nm);
    net_ip_to_str(info.dns, dns, sizeof dns);

    char line[80];
    snprintf(line, sizeof line, "wlan0: UP  SSID: %s", _wifi_ssid);
    sys_print(line); sys_putchar('\n');
    snprintf(line, sizeof line, "  inet %s  netmask %s", ip, nm);
    sys_print(line); sys_putchar('\n');
    snprintf(line, sizeof line, "  gateway %s  dns %s", gw, dns);
    sys_print(line); sys_putchar('\n');
}

/* ============================================================
 * ntp — synchronize time from NTP server
 * ============================================================ */
void net_app_ntp(const char *arg) {
    if (!net_is_connected()) {
        sys_print("ntp: not connected to WiFi\n");
        return;
    }

    const char *server = (arg && *arg) ? arg : "pool.ntp.org";
    sys_print("Syncing time from ");
    sys_print(server);
    sys_print("...\n");

    if (net_ntp_sync(server, 5000) == 0) {
        int h, m, s, yr, mo, dy;
        net_ntp_time(&h, &m, &s);
        net_ntp_date(&yr, &mo, &dy);
        char line[64];
        snprintf(line, sizeof line, "Time: %04d-%02d-%02d %02d:%02d:%02d UTC",
                 yr, mo, dy, h, m, s);
        sys_print(line);
        sys_putchar('\n');

        /* Convert to epoch ms (UTC) using days-from-civil algorithm */
        int y = yr - (mo <= 2);
        int era = (y >= 0 ? y : y - 399) / 400;
        unsigned yoe = (unsigned)(y - era * 400);
        unsigned doy = (153u * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + dy - 1;
        unsigned doe = yoe * 365u + yoe/4 - yoe/100 + doy;
        int64_t days = (int64_t)era * 146097 + (int64_t)doe - 719468;
        int64_t secs = days * 86400 + (int64_t)h * 3600 + (int64_t)m * 60 + s;
        sys_set_epoch_ms(secs * 1000);
        sys_print("RTC set from NTP.\n");
    } else {
        sys_print("NTP sync failed\n");
    }
}

/* ============================================================
 * dns — resolve a hostname
 * ============================================================ */
void net_app_dns(const char *arg) {
    if (!arg || !*arg) {
        sys_print("Usage: dns <hostname>\n");
        return;
    }
    if (!net_is_connected()) {
        sys_print("dns: not connected to WiFi\n");
        return;
    }

    uint32_t ip;
    if (net_dns_resolve(arg, &ip, 5000) == 0) {
        char ipstr[16];
        net_ip_to_str(ip, ipstr, sizeof ipstr);
        sys_print(arg);
        sys_print(" -> ");
        sys_print(ipstr);
        sys_putchar('\n');
    } else {
        sys_print("dns: resolution failed\n");
    }
}

/* ============================================================
 * fetch — HTTP GET and display body
 * ============================================================ */
typedef struct {
    char host[128];
    char path[256];
    uint16_t port;
    bool tls;
} _http_url_t;

static bool _http_parse_url(const char *url, _http_url_t *out) {
    if (!url || !*url || !out) return false;
    memset(out, 0, sizeof *out);
    out->port = 80;
    out->path[0] = '/';
    out->path[1] = '\0';

    const char *p = url;
    if (strncmp(p, "https://", 8) == 0) {
        out->tls = true;
        out->port = 443;
        p += 8;
    } else if (strncmp(p, "http://", 7) == 0) {
        p += 7;
    } else if (strstr(p, "://")) {
        return false;
    }

    const char *space = strchr(p, ' ');
    const char *path = strchr(p, '/');
    if (space && (!path || space < path)) path = space;
    size_t host_len = path ? (size_t)(path - p) : strlen(p);
    if (host_len == 0 || host_len >= sizeof out->host) return false;
    memcpy(out->host, p, host_len);
    out->host[host_len] = '\0';
    if (path) {
        while (*path == ' ') path++;
        if (*path) {
            strncpy(out->path, path, sizeof out->path - 1);
            out->path[sizeof out->path - 1] = '\0';
        }
    }

    char *colon = strrchr(out->host, ':');
    if (colon) {
        if (strchr(out->host, ']')) return false;
        char *end = NULL;
        unsigned long parsed = strtoul(colon + 1, &end, 10);
        if (end == colon + 1 || *end != '\0' || parsed == 0 || parsed > 65535)
            return false;
        out->port = (uint16_t)parsed;
        *colon = '\0';
    }
    return out->host[0] != '\0' && out->path[0] == '/';
}

#define HTTPS_CA_FILE "/CA.CRT"
#define HTTPS_CA_MAX  4096
static char _https_ca_pem[HTTPS_CA_MAX + 1];

static int _http_get(const _http_url_t *url, char *response, size_t cap,
                     int timeout_ms) {
    if (!url->tls)
        return net_http_get(url->host, url->port, url->path,
                            response, cap, timeout_ms);
    if (!sys_rtc_is_set()) {
        sys_print("HTTPS: set the clock with date or sync time before connecting\n");
        return -1;
    }

    fat_file_t ca_file;
    if (fat_open(HTTPS_CA_FILE, &ca_file) != FAT_OK ||
        ca_file.size == 0 || ca_file.size > HTTPS_CA_MAX) {
        sys_print("HTTPS: install a PEM CA certificate at /CA.CRT\n");
        return -1;
    }
    int32_t ca_len = fat_read(&ca_file, _https_ca_pem, HTTPS_CA_MAX);
    if (ca_len < 0 || (uint32_t)ca_len != ca_file.size) {
        sys_print("HTTPS: could not read /CA.CRT\n");
        return -1;
    }
    _https_ca_pem[ca_len] = '\0';
    int n = net_https_get(url->host, url->port, url->path,
                          _https_ca_pem, (size_t)ca_len, response, cap,
                          timeout_ms);
    if (n < 0) sys_print("HTTPS: TLS connection or certificate validation failed\n");
    return n;
}

void net_app_fetch(const char *arg) {
    if (!arg || !*arg) {
        sys_print("Usage: fetch <url>\n");
        sys_print("  e.g. fetch http://example.com/\n");
        sys_print("  e.g. fetch https://example.com/ (requires /CA.CRT)\n");
        return;
    }
    if (!net_is_connected()) {
        sys_print("fetch: not connected to WiFi\n");
        return;
    }

    _http_url_t url;
    if (!_http_parse_url(arg, &url)) {
        sys_print("fetch: invalid URL; use http:// or https:// host/path\n");
        return;
    }

    char line[160];
    snprintf(line, sizeof line, "GET %.60s:%u%.80s ...", url.host,
             (unsigned)url.port, url.path);
    sys_print(line);
    sys_putchar('\n');

    static char response[8192];
    int n = _http_get(&url, response, sizeof response, 15000);
    if (n < 0) {
        sys_print("fetch: request failed\n");
        return;
    }

    /* Display response body */
    for (int i = 0; i < n; i++) {
        char c = response[i];
        if (c == '\n' || (c >= ' ' && c < 127) || c == '\t')
            sys_putchar(c);
    }
    sys_putchar('\n');

    snprintf(line, sizeof line, "(%d bytes received)", n);
    sys_print(line);
    sys_putchar('\n');
}

/* ============================================================
 * wget — download a URL to a file on the SD card
 * ============================================================ */
void net_app_wget(const char *arg) {
    if (!arg || !*arg) {
        sys_print("Usage: wget <url> <file>\n");
        sys_print("  e.g. wget http://example.com/ /INDEX.HTM\n");
        sys_print("  e.g. wget https://example.com/ /INDEX.HTM (requires /CA.CRT)\n");
        return;
    }
    if (!net_is_connected()) {
        sys_print("wget: not connected to WiFi\n");
        return;
    }

    /* Split into URL and filename */
    char url_part[256] = "", file_part[128] = "";
    const char *sp = NULL;

    /* Find last space — everything after is the filename */
    for (const char *s = arg + strlen(arg) - 1; s > arg; s--) {
        if (*s == ' ') { sp = s; break; }
    }

    if (!sp) {
        sys_print("wget: missing output file\n");
        sys_print("Usage: wget <url> <file>\n");
        return;
    }

    size_t ulen = (size_t)(sp - arg);
    if (ulen > 255) ulen = 255;
    memcpy(url_part, arg, ulen);
    url_part[ulen] = '\0';
    sp++;
    while (*sp == ' ') sp++;
    strncpy(file_part, sp, 127);
    file_part[127] = '\0';

    _http_url_t url;
    if (!_http_parse_url(url_part, &url)) {
        sys_print("wget: invalid URL; use http:// or https:// host/path\n");
        return;
    }

    sys_print("Downloading ");
    sys_print(url.host);
    sys_print(url.path);
    sys_print(" -> ");
    sys_print(file_part);
    sys_putchar('\n');

    static char response[8192];
    int n = _http_get(&url, response, sizeof response, 20000);
    if (n <= 0) {
        sys_print("wget: download failed\n");
        return;
    }

    int rc = sys_fwrite(file_part, response, n);
    if (rc < 0) {
        sys_print("wget: file write failed\n");
        return;
    }

    char line[64];
    snprintf(line, sizeof line, "Saved %d bytes to %s", n, file_part);
    sys_print(line);
    sys_putchar('\n');
}

/* ============================================================
 * weather — fetch weather from wttr.in
 * ============================================================ */
void net_app_weather(const char *arg) {
    if (!net_is_connected()) {
        sys_print("weather: not connected to WiFi\n");
        return;
    }

    char path[128] = "/";
    if (arg && *arg) {
        snprintf(path, sizeof path, "/%s?format=3", arg);
    } else {
        strncpy(path, "/?format=3", sizeof path - 1);
        path[sizeof path - 1] = '\0';
    }

    sys_print("Fetching weather...\n");

    static char response[2048];
    int n = net_http_get("wttr.in", 80, path, response, sizeof response, 10000);
    if (n > 0) {
        for (int i = 0; i < n; i++) {
            char c = response[i];
            if (c == '\n' || (c >= ' ' && c < 127)) sys_putchar(c);
        }
        sys_putchar('\n');
    } else {
        sys_print("weather: request failed\n");
    }
}

/* ============================================================
 * irc — minimal IRC client
 * ============================================================ */
void net_app_irc(const char *arg) {
    if (!net_is_connected()) {
        sys_print("irc: not connected to WiFi\n");
        return;
    }

    char server[64] = "irc.libera.chat";
    uint16_t port = 6667;
    char nick[16] = "mellivora";
    char channel[32] = "";

    /* Parse: irc [server [#channel [nick]]] */
    if (arg && *arg) {
        char buf[128];
        strncpy(buf, arg, 127);
        buf[127] = '\0';
        char *tok = strtok(buf, " ");
        if (tok) { strncpy(server, tok, 63); server[63] = '\0'; }
        tok = strtok(NULL, " ");
        if (tok) { strncpy(channel, tok, 31); channel[31] = '\0'; }
        tok = strtok(NULL, " ");
        if (tok) { strncpy(nick, tok, 15); nick[15] = '\0'; }
    }

    sys_print("Connecting to ");
    sys_print(server);
    sys_print("...\n");

    uint32_t ip;
    if (net_dns_resolve(server, &ip, 5000) < 0) {
        sys_print("irc: DNS failed\n");
        return;
    }

    net_tcp_t *conn = net_tcp_connect(ip, port, 10000);
    if (!conn) {
        sys_print("irc: connection failed\n");
        return;
    }

    /* Send NICK and USER. cmd is sized to safely hold a full incoming
       512-byte IRC line plus formatting prefix. */
    char cmd[640];
    snprintf(cmd, sizeof cmd, "NICK %s\r\n", nick);
    net_tcp_send(conn, cmd, strlen(cmd));
    snprintf(cmd, sizeof cmd, "USER %s 0 * :Mellivora IRC\r\n", nick);
    net_tcp_send(conn, cmd, strlen(cmd));

    /* Join channel if specified */
    if (channel[0]) {
        sleep_ms(1000);
        net_poll();
        snprintf(cmd, sizeof cmd, "JOIN %s\r\n", channel);
        net_tcp_send(conn, cmd, strlen(cmd));
    }

    sys_print("Connected. Type /quit to exit, /join #channel, /msg nick text\n");

    char line[256];
    int lidx = 0;

    for (;;) {
        /* Check for incoming data */
        char rxbuf[512];
        int n = net_tcp_recv(conn, rxbuf, sizeof rxbuf - 1, 100);
        if (n > 0) {
            rxbuf[n] = '\0';

            /* Handle PING. Sized to safely echo a full 512-byte IRC line. */
            if (!strncmp(rxbuf, "PING ", 5)) {
                char pong[520];
                snprintf(pong, sizeof pong, "PONG %s", rxbuf + 5);
                net_tcp_send(conn, pong, strlen(pong));
            }

            /* Display received lines (strip formatting) */
            for (int i = 0; i < n; i++) {
                char c = rxbuf[i];
                if (c == '\n') { sys_putchar('\n'); }
                else if (c >= ' ' && c < 127) sys_putchar(c);
            }
        }

        /* Check for keyboard input */
        int ch = kbd_getc();
        if (ch < 0) { watchdog_update(); net_poll(); continue; }

        if (ch == '\r' || ch == '\n') {
            sys_putchar('\n');
            line[lidx] = '\0';

            if (!strcmp(line, "/quit")) {
                net_tcp_send(conn, "QUIT :bye\r\n", 11);
                break;
            }
            if (!strncmp(line, "/join ", 6)) {
                snprintf(cmd, sizeof cmd, "JOIN %s\r\n", line + 6);
                net_tcp_send(conn, cmd, strlen(cmd));
                strncpy(channel, line + 6, sizeof channel - 1);
                channel[sizeof channel - 1] = '\0';
            } else if (!strncmp(line, "/msg ", 5)) {
                snprintf(cmd, sizeof cmd, "PRIVMSG %s\r\n", line + 5);
                net_tcp_send(conn, cmd, strlen(cmd));
            } else if (line[0] == '/') {
                /* Raw IRC command */
                snprintf(cmd, sizeof cmd, "%s\r\n", line + 1);
                net_tcp_send(conn, cmd, strlen(cmd));
            } else if (channel[0] && lidx > 0) {
                /* Send to current channel */
                snprintf(cmd, sizeof cmd, "PRIVMSG %s :%s\r\n", channel, line);
                net_tcp_send(conn, cmd, strlen(cmd));
            }
            lidx = 0;
        } else if (ch == 8 || ch == 127) {
            if (lidx > 0) { lidx--; sys_putchar(8); sys_putchar(' '); sys_putchar(8); }
        } else if (ch == 0x03) { /* Ctrl+C */
            net_tcp_send(conn, "QUIT :bye\r\n", 11);
            break;
        } else if (lidx < 255) {
            line[lidx++] = (char)ch;
            sys_putchar((char)ch);
        }
    }

    net_tcp_close(conn);
    sys_print("IRC disconnected\n");
}

/* ============================================================
 * netstat — show connection pool status
 * ============================================================ */
void net_app_netstat(const char *arg) {
    (void)arg;
    sys_print("Network status:\n");
    if (net_is_connected()) {
        net_ifinfo_t info;
        net_get_ifinfo(&info);
        char ip[16];
        net_ip_to_str(info.ip, ip, sizeof ip);
        /* sized to fit IP (15) + max SSID (32) + decoration */
        char line[96];
        snprintf(line, sizeof line, "  wlan0: UP  %s  SSID: %s", ip, _wifi_ssid);
        sys_print(line);
        sys_putchar('\n');
    } else {
        sys_print("  wlan0: DOWN\n");
    }
    if (net_ntp_valid()) {
        int h, m, s;
        net_ntp_time(&h, &m, &s);
        char line[32];
        snprintf(line, sizeof line, "  NTP:   %02d:%02d:%02d UTC", h, m, s);
        sys_print(line);
        sys_putchar('\n');
    } else {
        sys_print("  NTP:   not synced\n");
    }
}

/* ============================================================
 * telnet — minimal telnet client
 * ============================================================ */
void net_app_telnet(const char *arg) {
    if (!arg || !*arg) {
        sys_print("Usage: telnet <host> [port]\n");
        return;
    }
    if (!net_is_connected()) {
        sys_print("telnet: not connected to WiFi\n");
        return;
    }

    char host[128] = "";
    uint16_t port = 23;
    const char *sp = strchr(arg, ' ');
    if (sp) {
        size_t hlen = (size_t)(sp - arg);
        if (hlen > 127) hlen = 127;
        memcpy(host, arg, hlen);
        host[hlen] = '\0';
        port = (uint16_t)atoi(sp + 1);
        if (port == 0) port = 23;
    } else {
        strncpy(host, arg, 127);
        host[127] = '\0';
    }

    sys_print("Connecting to ");
    sys_print(host);
    sys_print("...\n");

    uint32_t ip;
    if (net_dns_resolve(host, &ip, 5000) < 0) {
        sys_print("telnet: DNS failed\n");
        return;
    }

    net_tcp_t *conn = net_tcp_connect(ip, port, 10000);
    if (!conn) {
        sys_print("telnet: connection failed\n");
        return;
    }

    sys_print("Connected. Ctrl+C to disconnect.\n");

    for (;;) {
        /* Receive */
        char rxbuf[512];
        int n = net_tcp_recv(conn, rxbuf, sizeof rxbuf - 1, 100);
        if (n > 0) {
            for (int i = 0; i < n; i++) {
                char c = rxbuf[i];
                /* Skip telnet negotiation bytes (IAC = 0xFF) */
                if ((uint8_t)c == 0xFF) { i += 2; continue; }
                if (c == '\n' || (c >= ' ' && c < 127) || c == '\t' || c == '\r')
                    sys_putchar(c);
            }
        }

        /* Send keyboard input */
        int ch = kbd_getc();
        if (ch < 0) { watchdog_update(); net_poll(); continue; }
        if (ch == 0x03) break; /* Ctrl+C */
        char c = (char)ch;
        if (ch == '\r') {
            net_tcp_send(conn, "\r\n", 2);
            sys_putchar('\n');
        } else {
            net_tcp_send(conn, &c, 1);
            sys_putchar(c);
        }
    }

    net_tcp_close(conn);
    sys_print("\nConnection closed\n");
}

#endif /* PICO_CYW43_SUPPORTED */
