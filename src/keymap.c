#include "keymap.h"

#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* X11 keycodes for Linux evdev input codes (keycode = input code + 8). */
#define KC_HOME 110
#define KC_MENU 147
#define KC_BACK 166
#define KC_MUTE (113 + 8)
#define KC_VOLUME_DOWN (114 + 8)
#define KC_VOLUME_UP (115 + 8)
#define KC_POWER (116 + 8)

static const char *const ACTION_KEYS[THYME_ACTION_COUNT] = {
    "home", "back", "menu", "volume_up", "volume_down", "mute", "power"
};

static bool fail(char *err, size_t n, const char *fmt, ...)
{
    if (err && n > 0) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(err, n, fmt, ap);
        va_end(ap);
    }
    return false;
}

static void set_action(thyme_keymap_t *km, int action, const KeyCode *keys, int count)
{
    thyme_action_keys_t *a = &km->actions[action];
    memset(a, 0, sizeof(*a));
    if (count > THYME_KEYMAP_MAX_KEYS) count = THYME_KEYMAP_MAX_KEYS;
    for (int i = 0; i < count; i++) a->keys[i] = keys[i];
    a->count = count;
}

void thyme_keymap_defaults(thyme_keymap_t *km)
{
    if (!km) return;
    memset(km, 0, sizeof(*km));
    const KeyCode home[] = {KC_HOME};
    const KeyCode back[] = {KC_BACK};
    const KeyCode menu[] = {KC_MENU};
    const KeyCode vol_up[] = {KC_VOLUME_UP};
    const KeyCode vol_down[] = {KC_VOLUME_DOWN};
    const KeyCode mute[] = {KC_MUTE};
    const KeyCode power[] = {KC_POWER};
    set_action(km, THYME_ACTION_HOME, home, 1);
    set_action(km, THYME_ACTION_BACK, back, 1);
    set_action(km, THYME_ACTION_MENU, menu, 1);
    set_action(km, THYME_ACTION_VOLUME_UP, vol_up, 1);
    set_action(km, THYME_ACTION_VOLUME_DOWN, vol_down, 1);
    set_action(km, THYME_ACTION_MUTE, mute, 1);
    set_action(km, THYME_ACTION_POWER, power, 1);
}

int thyme_keymap_action_for(const thyme_keymap_t *km, KeyCode kc)
{
    if (!km || kc == 0) return -1;
    for (int a = 0; a < THYME_ACTION_COUNT; a++) {
        for (int i = 0; i < km->actions[a].count; i++) {
            if (km->actions[a].keys[i] == kc) return a;
        }
    }
    return -1;
}

bool thyme_keymap_assign(thyme_keymap_t *km, int action, KeyCode kc)
{
    if (!km || action < 0 || action >= THYME_ACTION_COUNT || kc == 0) return false;
    /* A physical button belongs to exactly one action. */
    for (int a = 0; a < THYME_ACTION_COUNT; a++) {
        thyme_action_keys_t *act = &km->actions[a];
        int out = 0;
        for (int i = 0; i < act->count; i++) {
            if (act->keys[i] != kc) act->keys[out++] = act->keys[i];
        }
        act->count = out;
    }
    set_action(km, action, &kc, 1);
    return true;
}

const char *thyme_action_name(int action)
{
    switch (action) {
    case THYME_ACTION_HOME: return "Home";
    case THYME_ACTION_BACK: return "Back";
    case THYME_ACTION_MENU: return "Menu / Recents";
    case THYME_ACTION_VOLUME_UP: return "Volume Up";
    case THYME_ACTION_VOLUME_DOWN: return "Volume Down";
    case THYME_ACTION_MUTE: return "Mute";
    case THYME_ACTION_POWER: return "Power";
    default: return "?";
    }
}

void thyme_keymap_format_key(KeyCode kc, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    const char *name = NULL;
    switch (kc) {
    case KC_HOME: name = "Home"; break;
    case KC_MENU: name = "Menu"; break;
    case KC_BACK: name = "Back"; break;
    case 217 + 8: name = "Search"; break;
    case 113 + 8: name = "Mute"; break;
    case 114 + 8: name = "Volume Down"; break;
    case 115 + 8: name = "Volume Up"; break;
    case 212 + 8: name = "Camera"; break;
    case 116 + 8: name = "Power"; break;
    default: break;
    }
    if (name) snprintf(out, cap, "%s (%u)", name, (unsigned)kc);
    else snprintf(out, cap, "Keycode %u", (unsigned)kc);
}

void thyme_keymap_format_action(const thyme_keymap_t *km, int action, char *out, size_t cap)
{
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!km || action < 0 || action >= THYME_ACTION_COUNT) {
        snprintf(out, cap, "Unassigned");
        return;
    }
    size_t used = 0;
    for (int i = 0; i < km->actions[action].count; i++) {
        char buf[48];
        thyme_keymap_format_key(km->actions[action].keys[i], buf, sizeof(buf));
        int n = snprintf(out + used, cap - used, "%s%s", used ? ", " : "", buf);
        if (n < 0 || (size_t)n >= cap - used) break;
        used += (size_t)n;
    }
    if (out[0] == '\0') snprintf(out, cap, "Unassigned");
}

static const char *config_path_for(const char *leaf)
{
    static char path[PATH_MAX];
    const char *xdg = getenv("XDG_CONFIG_HOME");
    const char *home = getenv("HOME");
    if (xdg && xdg[0]) {
        snprintf(path, sizeof(path), "%s/thymewm/%s", xdg, leaf);
    } else if (home && home[0]) {
        snprintf(path, sizeof(path), "%s/.config/thymewm/%s", home, leaf);
    } else {
        snprintf(path, sizeof(path), "thymewm-%s", leaf);
    }
    return path;
}

const char *thyme_keymap_config_path(void)
{
    return config_path_for("buttons.conf");
}

const char *thyme_config_path(const char *leaf)
{
    return config_path_for(leaf);
}

static bool ensure_parent_dir(const char *path, char *err, size_t err_size)
{
    char dir[PATH_MAX];
    snprintf(dir, sizeof(dir), "%s", path);
    char *slash = strrchr(dir, '/');
    if (!slash || slash == dir) return true;
    *slash = '\0';
    char *p = dir;
    if (*p == '/') p++;
    while ((p = strchr(p, '/')) != NULL) {
        *p = '\0';
        if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
            return fail(err, err_size, "cannot create %s: %s", dir, strerror(errno));
        }
        *p = '/';
        p++;
    }
    if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
        return fail(err, err_size, "cannot create %s: %s", dir, strerror(errno));
    }
    return true;
}

void thyme_settings_defaults(thyme_settings_t *s)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->virtual_nav = false;
    s->wifi = false;
    s->bluetooth = false;
    s->volume = -1;
    s->brightness = -1;
}

static bool parse_on(const char *val)
{
    return strncmp(val, "on", 2) == 0 || strncmp(val, "true", 4) == 0 || val[0] == '1';
}

bool thyme_settings_load(thyme_settings_t *s)
{
    if (!s) return false;
    thyme_settings_defaults(s);
    const char *path = config_path_for("settings.conf");
    FILE *f = fopen(path, "r");
    if (!f) return false;
    char line[256];
    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || *p == '\0') continue;
        char *eq = strchr(p, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = p;
        size_t kl = strlen(key);
        while (kl > 0 && (key[kl - 1] == ' ' || key[kl - 1] == '\t')) key[--kl] = '\0';
        char *val = eq + 1;
        while (*val == ' ' || *val == '\t') val++;
        if (strcmp(key, "virtual_nav") == 0) {
            s->virtual_nav = parse_on(val);
        } else if (strcmp(key, "wifi") == 0) {
            s->wifi = parse_on(val);
        } else if (strcmp(key, "bluetooth") == 0) {
            s->bluetooth = parse_on(val);
        } else if (strcmp(key, "volume") == 0 || strcmp(key, "brightness") == 0) {
            int v = atoi(val);
            if (v >= 0 && v <= 100) {
                if (key[0] == 'v') s->volume = v;
                else s->brightness = v;
            }
        }
    }
    fclose(f);
    return true;
}

bool thyme_settings_save(const thyme_settings_t *s, char *err, size_t err_size)
{
    if (!s) return false;
    const char *path = config_path_for("settings.conf");
    if (!ensure_parent_dir(path, err, err_size)) return false;
    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return fail(err, err_size, "cannot write %s: %s", tmp, strerror(errno));
    fprintf(f, "# ThymeWM settings\n"
               "virtual_nav = %s\n"
               "wifi = %s\n"
               "bluetooth = %s\n",
            s->virtual_nav ? "on" : "off",
            s->wifi ? "on" : "off",
            s->bluetooth ? "on" : "off");
    if (s->volume >= 0) fprintf(f, "volume = %d\n", s->volume);
    if (s->brightness >= 0) fprintf(f, "brightness = %d\n", s->brightness);
    if (fclose(f) != 0) {
        remove(tmp);
        return fail(err, err_size, "cannot close %s: %s", tmp, strerror(errno));
    }
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return fail(err, err_size, "cannot replace %s: %s", path, strerror(errno));
    }
    return true;
}

bool thyme_settings_virtual_nav_load(void)
{
    thyme_settings_t s;
    thyme_settings_load(&s);
    return s.virtual_nav;
}

bool thyme_settings_virtual_nav_save(bool enabled, char *err, size_t err_size)
{
    thyme_settings_t s;
    thyme_settings_load(&s);
    s.virtual_nav = enabled;
    return thyme_settings_save(&s, err, err_size);
}

bool thyme_keymap_save(const thyme_keymap_t *km, char *err, size_t err_size)
{
    if (!km) return false;
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s", thyme_keymap_config_path());
    if (!ensure_parent_dir(path, err, err_size)) return false;

    char tmp[PATH_MAX + 8];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return fail(err, err_size, "cannot write %s: %s", tmp, strerror(errno));
    fputs("# ThymeWM physical button mapping: X11 keycodes (Linux evdev code + 8)\n", f);
    for (int a = 0; a < THYME_ACTION_COUNT; a++) {
        fprintf(f, "%s =", ACTION_KEYS[a]);
        for (int i = 0; i < km->actions[a].count; i++) {
            fprintf(f, " %u", (unsigned)km->actions[a].keys[i]);
        }
        fputc('\n', f);
    }
    if (fclose(f) != 0) {
        remove(tmp);
        return fail(err, err_size, "cannot close %s: %s", tmp, strerror(errno));
    }
    if (rename(tmp, path) != 0) {
        remove(tmp);
        return fail(err, err_size, "cannot replace %s: %s", path, strerror(errno));
    }
    return true;
}

bool thyme_keymap_load(thyme_keymap_t *km, char *err, size_t err_size)
{
    if (!km) return false;
    thyme_keymap_defaults(km);
    const char *path = thyme_keymap_config_path();
    FILE *f = fopen(path, "r");
    if (!f) {
        if (errno == ENOENT) return true; /* no overrides yet: defaults are fine */
        return fail(err, err_size, "cannot read %s: %s", path, strerror(errno));
    }

    bool ok = true;
    char line[512];
    while (fgets(line, sizeof(line), f)) {
        char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        if (*s == '#' || *s == '\n' || *s == '\0') continue;
        char *eq = strchr(s, '=');
        if (!eq) continue;
        *eq = '\0';
        char *key = s;
        size_t kl = strlen(key);
        while (kl > 0 && (key[kl - 1] == ' ' || key[kl - 1] == '\t')) key[--kl] = '\0';
        int action = -1;
        for (int a = 0; a < THYME_ACTION_COUNT; a++) {
            if (strcmp(key, ACTION_KEYS[a]) == 0) action = a;
        }
        if (action < 0) continue;

        KeyCode keys[THYME_KEYMAP_MAX_KEYS];
        int count = 0;
        char *save = NULL;
        for (char *tok = strtok_r(eq + 1, " \t\r\n", &save); tok && count < THYME_KEYMAP_MAX_KEYS;
             tok = strtok_r(NULL, " \t\r\n", &save)) {
            char *end = NULL;
            errno = 0;
            long v = strtol(tok, &end, 0);
            if (errno == 0 && end && *end == '\0' && v >= 8 && v <= 255) {
                keys[count++] = (KeyCode)v;
            }
        }
        /* An empty action line is valid and means "unassigned". */
        set_action(km, action, keys, count);
    }
    fclose(f);
    if (!ok) thyme_keymap_defaults(km);
    return ok;
}
