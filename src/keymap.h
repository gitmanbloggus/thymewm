#ifndef THYMEWM_KEYMAP_H
#define THYMEWM_KEYMAP_H

#include <stdbool.h>
#include <stddef.h>
#include <X11/Xlib.h>

#define THYME_ACTION_HOME 0
#define THYME_ACTION_BACK 1
#define THYME_ACTION_MENU 2
#define THYME_ACTION_VOLUME_UP 3
#define THYME_ACTION_VOLUME_DOWN 4
#define THYME_ACTION_MUTE 5
#define THYME_ACTION_POWER 6
#define THYME_ACTION_COUNT 7
#define THYME_KEYMAP_MAX_KEYS 4

typedef struct {
    KeyCode keys[THYME_KEYMAP_MAX_KEYS];
    int count;
} thyme_action_keys_t;

typedef struct {
    thyme_action_keys_t actions[THYME_ACTION_COUNT];
} thyme_keymap_t;

/*
 * Physical buttons -> Home / Back / Menu(Recents), stored as raw X11 keycodes
 * (evdev Linux keycode + 8) in $XDG_CONFIG_HOME/thymewm/buttons.conf.
 * Keycodes are used instead of keysyms so capture works even for buttons that
 * X11 does not assign a symbol to.
 */
void thyme_keymap_defaults(thyme_keymap_t *km);
int thyme_keymap_action_for(const thyme_keymap_t *km, KeyCode kc);
bool thyme_keymap_assign(thyme_keymap_t *km, int action, KeyCode kc);
const char *thyme_keymap_config_path(void);
bool thyme_keymap_load(thyme_keymap_t *km, char *err, size_t err_size);
bool thyme_keymap_save(const thyme_keymap_t *km, char *err, size_t err_size);
const char *thyme_action_name(int action);
void thyme_keymap_format_action(const thyme_keymap_t *km, int action, char *out, size_t cap);
void thyme_keymap_format_key(KeyCode kc, char *out, size_t cap);

/* General ThymeWM settings (settings.conf next to buttons.conf). */
typedef struct {
    bool virtual_nav;   /* Android-style Back/Home/Recents bar, default off */
    bool wifi;          /* persisted Wi-Fi interface preference */
    bool bluetooth;     /* persisted Bluetooth preference */
    int volume;         /* 0-100, -1 = leave hardware default */
    int brightness;     /* 0-100, -1 = leave hardware default */
} thyme_settings_t;

/* Path of a ThymeWM config file under $XDG_CONFIG_HOME/thymewm (or ~/.config). */
const char *thyme_config_path(const char *leaf);

void thyme_settings_defaults(thyme_settings_t *s);
bool thyme_settings_load(thyme_settings_t *s);
bool thyme_settings_save(const thyme_settings_t *s, char *err, size_t err_size);

bool thyme_settings_virtual_nav_load(void);
bool thyme_settings_virtual_nav_save(bool enabled, char *err, size_t err_size);

#endif /* THYMEWM_KEYMAP_H */
