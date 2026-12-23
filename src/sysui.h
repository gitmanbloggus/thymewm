#ifndef THYMEWM_SYSUI_H
#define THYMEWM_SYSUI_H

#include <stdbool.h>

/* Hardware controls used by the quick panel and Settings. */
int thyme_sys_volume_get(void);          /* 0-100, -1 when unavailable */
bool thyme_sys_volume_set(int percent);

bool thyme_sys_battery(int *percent, bool *charging); /* capacity + charger state */
int thyme_sys_brightness_get(void);      /* 0-100, -1 when unavailable */
bool thyme_sys_brightness_set(int percent);

bool thyme_sys_wifi_available(void);
bool thyme_sys_wifi_get(void);
bool thyme_sys_wifi_set(bool on);

bool thyme_sys_bluetooth_available(void);
bool thyme_sys_bluetooth_get(void);
bool thyme_sys_bluetooth_set(bool on);

#endif /* THYMEWM_SYSUI_H */
