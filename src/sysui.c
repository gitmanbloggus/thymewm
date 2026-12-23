#include "sysui.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#if defined(__linux__)
#include <net/if.h>
#include <sound/asound.h>
#endif

#ifndef AF_BLUETOOTH
#define AF_BLUETOOTH 31
#endif
#define THYME_VOLUME_CONTROL "Master Playback Volume"
#define THYME_BT_HCIDEVUP 0x400448c9U
#define THYME_BT_HCIDEVDOWN 0x400448caU

#if defined(__linux__)
static int open_alsa_ctl(void)
{
    for (int card = 0; card < 4; card++) {
        char path[64];
        snprintf(path, sizeof(path), "/dev/snd/controlC%d", card);
        int fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd >= 0) return fd;
    }
    return -1;
}

static void fill_alsa_id(struct snd_ctl_elem_id *id)
{
    memset(id, 0, sizeof(*id));
    id->iface = SNDRV_CTL_ELEM_IFACE_MIXER;
    id->device = 0;
    id->subdevice = 0;
    id->index = 0;
    /* snd_ctl_elem_id.name is a fixed 44-byte field. */
    memcpy(id->name, THYME_VOLUME_CONTROL, sizeof(THYME_VOLUME_CONTROL));
}
#endif

int thyme_sys_volume_get(void)
{
#if defined(__linux__)
    int fd = open_alsa_ctl();
    if (fd < 0) return -1;
    struct snd_ctl_elem_value v;
    memset(&v, 0, sizeof(v));
    fill_alsa_id(&v.id);
    int out = -1;
    if (ioctl(fd, SNDRV_CTL_IOCTL_ELEM_READ, &v) == 0) {
        long val = v.value.integer.value[0];
        if (val >= 0 && val <= 100) out = (int)val;
    }
    close(fd);
    return out;
#else
    return -1;
#endif
}

bool thyme_sys_volume_set(int percent)
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
#if defined(__linux__)
    int fd = open_alsa_ctl();
    if (fd < 0) return false;
    struct snd_ctl_elem_value v;
    memset(&v, 0, sizeof(v));
    fill_alsa_id(&v.id);
    v.value.integer.value[0] = percent;
    bool ok = ioctl(fd, SNDRV_CTL_IOCTL_ELEM_WRITE, &v) >= 0;
    close(fd);
    return ok;
#else
    (void)percent;
    return false;
#endif
}

static bool read_sys_int(const char *dir, const char *name, int *out)
{
    char path[600];
    int n = snprintf(path, sizeof(path), "%s/%s", dir, name);
    if (n < 0 || (size_t)n >= sizeof(path)) return false;
    FILE *f = fopen(path, "r");
    if (!f) return false;
    int v = 0;
    int got = fscanf(f, "%d", &v);
    fclose(f);
    if (got != 1) return false;
    if (out) *out = v;
    return true;
}

static bool read_sys_str(const char *dir, const char *name, char *out, size_t cap)
{
    if (!out || cap == 0) return false;
    out[0] = '\0';
    char path[600];
    int n = snprintf(path, sizeof(path), "%s/%s", dir, name);
    if (n < 0 || (size_t)n >= sizeof(path)) return false;
    FILE *f = fopen(path, "r");
    if (!f) return false;
    bool ok = fgets(out, (int)cap, f) != NULL;
    fclose(f);
    if (!ok) return false;
    size_t len = strlen(out);
    while (len > 0 && (out[len - 1] == '\n' || out[len - 1] == '\r' ||
                       out[len - 1] == ' ' || out[len - 1] == '\t')) {
        out[--len] = '\0';
    }
    return true;
}

bool thyme_sys_battery(int *percent, bool *charging)
{
    if (percent) *percent = 0;
    if (charging) *charging = false;
#if defined(__linux__)
    const char *base = getenv("THYMEWM_POWER_SUPPLY_DIR");
    if (!base || !base[0]) base = "/sys/class/power_supply";
    DIR *d = opendir(base);
    if (!d) return false;
    bool have_pct = false;
    bool charge = false;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char dir[512];
        snprintf(dir, sizeof(dir), "%s/%s", base, ent->d_name);
        char type[32] = "";
        if (!read_sys_str(dir, "type", type, sizeof(type))) continue;
        char status[32] = "";
        read_sys_str(dir, "status", status, sizeof(status));
        int online = 0;
        bool have_online = read_sys_int(dir, "online", &online);
        if (strcmp(type, "Battery") == 0) {
            int cap = -1;
            if (!have_pct && read_sys_int(dir, "capacity", &cap) && cap >= 0 && cap <= 100) {
                if (percent) *percent = cap;
                have_pct = true;
            }
            if (!have_pct) {
                char level[32] = "";
                if (read_sys_str(dir, "capacity_level", level, sizeof(level))) {
                    int approx = -1;
                    if (strcasecmp(level, "Full") == 0) approx = 100;
                    else if (strcasecmp(level, "High") == 0) approx = 80;
                    else if (strcasecmp(level, "Medium") == 0 || strcasecmp(level, "Normal") == 0) approx = 50;
                    else if (strcasecmp(level, "Low") == 0) approx = 20;
                    else if (strcasecmp(level, "Critical") == 0) approx = 5;
                    if (approx >= 0) {
                        if (percent) *percent = approx;
                        have_pct = true;
                    }
                }
            }
            if (strcasecmp(status, "Charging") == 0) charge = true;
        } else if (strcmp(type, "USB") == 0 || strcmp(type, "Mains") == 0 ||
                   strcmp(type, "AC") == 0) {
            if ((have_online && online != 0) || strcasecmp(status, "Charging") == 0) {
                charge = true;
            }
        }
    }
    closedir(d);
    if (charging) *charging = charge;
    return have_pct;
#else
    return false;
#endif
}

static bool find_backlight(char *dir_out, size_t cap, int *max_out)
{
#if defined(__linux__)
    const char *base = "/sys/class/backlight";
    DIR *d = opendir(base);
    if (d) {
        struct dirent *ent;
        while ((ent = readdir(d)) != NULL) {
            if (ent->d_name[0] == '.') continue;
            char path[512];
            snprintf(path, sizeof(path), "%s/%s/max_brightness", base, ent->d_name);
            FILE *f = fopen(path, "r");
            if (!f) continue;
            int max = 0;
            int got = fscanf(f, "%d", &max);
            fclose(f);
            if (got == 1 && max > 0) {
                snprintf(dir_out, cap, "%s/%s", base, ent->d_name);
                *max_out = max;
                closedir(d);
                return true;
            }
        }
        closedir(d);
    }
#endif
    (void)dir_out;
    (void)cap;
    (void)max_out;
    return false;
}

int thyme_sys_brightness_get(void)
{
#if defined(__linux__)
    char dir[512];
    int max = 0;
    if (!find_backlight(dir, sizeof(dir), &max)) return -1;
    char path[600];
    snprintf(path, sizeof(path), "%s/brightness", dir);
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    int val = 0;
    int got = fscanf(f, "%d", &val);
    fclose(f);
    if (got != 1) return -1;
    int pct = (val * 100 + max / 2) / max;
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    return pct;
#else
    return -1;
#endif
}

bool thyme_sys_brightness_set(int percent)
{
    if (percent < 1) percent = 1;
    if (percent > 100) percent = 100;
#if defined(__linux__)
    char dir[512];
    int max = 0;
    if (!find_backlight(dir, sizeof(dir), &max)) return false;
    int val = (percent * max + 50) / 100;
    if (val < 1) val = 1;
    if (val > max) val = max;
    char path[600];
    snprintf(path, sizeof(path), "%s/brightness", dir);
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return false;
    char buf[24];
    int n = snprintf(buf, sizeof(buf), "%d\n", val);
    ssize_t wr = write(fd, buf, (size_t)n);
    close(fd);
    return wr == n;
#else
    (void)percent;
    return false;
#endif
}

bool thyme_sys_wifi_available(void)
{
#if defined(__linux__)
    return if_nametoindex("wlan0") != 0;
#else
    return false;
#endif
}

bool thyme_sys_wifi_get(void)
{
#if defined(__linux__)
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "wlan0");
    bool up = false;
    if (ioctl(fd, SIOCGIFFLAGS, &ifr) == 0) up = (ifr.ifr_flags & IFF_UP) != 0;
    close(fd);
    return up;
#else
    return false;
#endif
}

bool thyme_sys_wifi_set(bool on)
{
#if defined(__linux__)
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    struct ifreq ifr;
    memset(&ifr, 0, sizeof(ifr));
    snprintf(ifr.ifr_name, sizeof(ifr.ifr_name), "wlan0");
    if (ioctl(fd, SIOCGIFFLAGS, &ifr) != 0) {
        close(fd);
        return false;
    }
    if (on) ifr.ifr_flags |= IFF_UP;
    else ifr.ifr_flags &= (short)~IFF_UP;
    bool ok = ioctl(fd, SIOCSIFFLAGS, &ifr) == 0;
    close(fd);
    return ok;
#else
    (void)on;
    return false;
#endif
}

bool thyme_sys_bluetooth_available(void)
{
    struct stat st;
    return stat("/sys/class/bluetooth/hci0", &st) == 0;
}

bool thyme_sys_bluetooth_get(void)
{
#if defined(__linux__)
    if (!thyme_sys_bluetooth_available()) return false;
    int fd = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, 1 /* BTPROTO_HCI */);
    if (fd < 0) return false;
    bool up = ioctl(fd, THYME_BT_HCIDEVUP, 0) == 0 || errno == EALREADY;
    close(fd);
    return up;
#else
    return false;
#endif
}

bool thyme_sys_bluetooth_set(bool on)
{
#if defined(__linux__)
    if (!thyme_sys_bluetooth_available()) return false;
    int fd = socket(AF_BLUETOOTH, SOCK_RAW | SOCK_CLOEXEC, 1 /* BTPROTO_HCI */);
    if (fd < 0) return false;
    unsigned long req = on ? THYME_BT_HCIDEVUP : THYME_BT_HCIDEVDOWN;
    bool ok = ioctl(fd, req, 0) == 0 || errno == EALREADY;
    close(fd);
    return ok;
#else
    (void)on;
    return false;
#endif
}
