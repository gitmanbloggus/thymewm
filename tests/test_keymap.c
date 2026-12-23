#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "keymap.h"

static int failures;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                          \
        }                                                                        \
    } while (0)

int main(void)
{
    char tmp[] = "/tmp/thymewm-keymap-XXXXXX";
    if (!mkdtemp(tmp)) {
        perror("mkdtemp");
        return 2;
    }
    setenv("XDG_CONFIG_HOME", tmp, 1);
    setenv("HOME", tmp, 1);

    thyme_keymap_t km;
    thyme_keymap_defaults(&km);
    CHECK(thyme_keymap_action_for(&km, 110) == THYME_ACTION_HOME);
    CHECK(thyme_keymap_action_for(&km, 147) == THYME_ACTION_MENU);
    CHECK(thyme_keymap_action_for(&km, 166) == THYME_ACTION_BACK);
    CHECK(thyme_keymap_action_for(&km, 123) == THYME_ACTION_VOLUME_UP);
    CHECK(thyme_keymap_action_for(&km, 122) == THYME_ACTION_VOLUME_DOWN);
    CHECK(thyme_keymap_action_for(&km, 121) == THYME_ACTION_MUTE);
    CHECK(thyme_keymap_action_for(&km, 124) == THYME_ACTION_POWER);
    CHECK(thyme_keymap_action_for(&km, 225) == -1);

    /* Capturing an unmapped keycode (e.g. Search, 225) for Menu. */
    CHECK(thyme_keymap_assign(&km, THYME_ACTION_MENU, 225));
    CHECK(thyme_keymap_action_for(&km, 225) == THYME_ACTION_MENU);
    CHECK(thyme_keymap_action_for(&km, 147) == -1);

    /* Reassigning moves the keycode away from its previous action. */
    CHECK(thyme_keymap_assign(&km, THYME_ACTION_HOME, 225));
    CHECK(thyme_keymap_action_for(&km, 225) == THYME_ACTION_HOME);
    CHECK(km.actions[THYME_ACTION_MENU].count == 0);
    CHECK(thyme_keymap_action_for(&km, 110) == -1);

    char label[96];
    thyme_keymap_format_action(&km, THYME_ACTION_HOME, label, sizeof(label));
    CHECK(strcmp(label, "Search (225)") == 0);
    thyme_keymap_format_action(&km, THYME_ACTION_MENU, label, sizeof(label));
    CHECK(strcmp(label, "Unassigned") == 0);

    char err[256] = "";
    CHECK(thyme_keymap_save(&km, err, sizeof(err)));
    if (err[0] != '\0') fprintf(stderr, "save error: %s\n", err);

    thyme_keymap_t loaded;
    CHECK(thyme_keymap_load(&loaded, err, sizeof(err)));
    CHECK(thyme_keymap_action_for(&loaded, 225) == THYME_ACTION_HOME);
    CHECK(loaded.actions[THYME_ACTION_BACK].count == 1);
    CHECK(loaded.actions[THYME_ACTION_BACK].keys[0] == 166);

    /* Virtual nav bar defaults off and persists. */
    CHECK(!thyme_settings_virtual_nav_load());
    CHECK(thyme_settings_virtual_nav_save(true, err, sizeof(err)));
    CHECK(thyme_settings_virtual_nav_load());
    CHECK(thyme_settings_virtual_nav_save(false, err, sizeof(err)));
    CHECK(!thyme_settings_virtual_nav_load());

    /* Other Settings values share settings.conf without clobbering virtual_nav. */
    thyme_settings_t st;
    thyme_settings_defaults(&st);
    CHECK(st.volume == -1 && st.brightness == -1);
    CHECK(thyme_settings_load(&st));
    st.virtual_nav = true;
    st.wifi = true;
    st.bluetooth = true;
    st.volume = 55;
    st.brightness = 41;
    CHECK(thyme_settings_save(&st, err, sizeof(err)));
    memset(&st, 0, sizeof(st));
    CHECK(thyme_settings_load(&st));
    CHECK(st.virtual_nav && st.wifi && st.bluetooth);
    CHECK(st.volume == 55 && st.brightness == 41);

    if (failures) {
        fprintf(stderr, "%d keymap test(s) failed\n", failures);
        return 1;
    }
    printf("keymap tests passed\n");
    return 0;
}
