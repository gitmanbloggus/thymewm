#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "launcher.h"

static int failures;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static void add_app(thyme_apps_t *apps, const char *id, bool home)
{
    if (apps->count >= THYME_APP_MAX) return;
    thyme_app_t *a = &apps->apps[apps->count++];
    memset(a, 0, sizeof(*a));
    snprintf(a->id, sizeof(a->id), "%s", id);
    snprintf(a->name, sizeof(a->name), "%s", id);
    a->home = home;
}

int main(void)
{
    char tmp[] = "/tmp/thymewm-launcher-XXXXXX";
    if (!mkdtemp(tmp)) {
        perror("mkdtemp");
        return 2;
    }
    setenv("XDG_CONFIG_HOME", tmp, 1);
    setenv("HOME", tmp, 1);

    thyme_apps_t apps;
    memset(&apps, 0, sizeof(apps));
    add_app(&apps, "messages", true);
    add_app(&apps, "camera", true);
    add_app(&apps, "terminal", false);

    thyme_theme_t theme;
    memset(&theme, 0, sizeof(theme));
    theme.launcher.style = THYME_LAUNCHER_ICONS;
    theme.widget_count = 1;
    theme.widgets[0].type = THYME_WIDGET_CLOCK;

    thyme_layout_t layout;
    thyme_layout_defaults(&layout, &theme, &apps);
    CHECK(layout.screen_count == 1);
    CHECK(layout.screens[0].app_count == 2);
    CHECK(strcmp(layout.screens[0].app_ids[0], "messages") == 0);
    CHECK(thyme_layout_has_widget(&layout, 0, THYME_WIDGET_CLOCK));
    CHECK(!thyme_layout_has_widget(&layout, 0, THYME_WIDGET_SEARCH));

    CHECK(thyme_layout_add_screen(&layout, 0));
    CHECK(layout.screen_count == 2);
    CHECK(layout.current == 1);
    CHECK(thyme_layout_add_widget(&layout, 1, THYME_WIDGET_SEARCH));
    CHECK(thyme_layout_has_widget(&layout, 1, THYME_WIDGET_SEARCH));
    CHECK(thyme_layout_move_app_to_screen(&layout, 0, 0, 1));
    CHECK(layout.screens[0].app_count == 1);
    CHECK(layout.screens[1].app_count == 1);
    CHECK(strcmp(layout.screens[1].app_ids[0], "messages") == 0);
    CHECK(thyme_layout_move_app(&layout, 0, 0, 0) == false);

    /* Reorder within a screen. */
    CHECK(thyme_layout_append_app(&layout, 1, "camera"));
    CHECK(layout.screens[1].app_count == 2);
    CHECK(thyme_layout_move_app(&layout, 1, 1, 0));
    CHECK(strcmp(layout.screens[1].app_ids[0], "camera") == 0);
    CHECK(strcmp(layout.screens[1].app_ids[1], "messages") == 0);

    char err[256] = "";
    CHECK(thyme_layout_save(&layout, err, sizeof(err)));
    if (err[0] != '\0') fprintf(stderr, "save error: %s\n", err);

    thyme_layout_t loaded;
    CHECK(thyme_layout_load(&loaded, &theme, &apps, false, err, sizeof(err)));
    CHECK(loaded.screen_count == 2);
    CHECK(loaded.current == 1);
    CHECK(loaded.screens[1].app_count == 2);
    CHECK(strcmp(loaded.screens[1].app_ids[0], "camera") == 0);
    CHECK(thyme_layout_has_widget(&loaded, 1, THYME_WIDGET_SEARCH));
    CHECK(!thyme_layout_has_widget(&loaded, 1, THYME_WIDGET_CLOCK));
    CHECK(thyme_layout_add_widget_id(&loaded, 1, "org.example.demo"));
    CHECK(thyme_layout_has_widget_id(&loaded, 1, "org.example.demo"));
    int custom_wi = thyme_layout_find_widget_id(&loaded, 1, "org.example.demo");
    CHECK(custom_wi >= 0);
    CHECK(thyme_layout_move_widget_to_slot(&loaded, 1, custom_wi, 2, 1));

    CHECK(loaded.screens[1].app_col[0] == 0 && loaded.screens[1].app_row[0] == 0);
    CHECK(thyme_layout_move_app_to_slot(&loaded, 1, 0, 3, 2));
    CHECK(loaded.screens[1].app_col[0] == 3 && loaded.screens[1].app_row[0] == 2);
    /* Occupied target swaps; empty target leaves a gap. */
    CHECK(thyme_layout_move_app_to_slot(&loaded, 1, 0, 0, 1));
    CHECK(loaded.screens[1].app_col[0] == 0 && loaded.screens[1].app_row[0] == 1);
    CHECK(loaded.screens[1].app_col[1] == 1 && loaded.screens[1].app_row[1] == 0);
    CHECK(thyme_layout_move_app_to_slot(&loaded, 1, 0, 2, 4));
    CHECK(loaded.screens[1].app_col[0] == 2 && loaded.screens[1].app_row[0] == 4);
    CHECK(thyme_layout_move_app_to_slot(&loaded, 1, 0, 9, 0) == false);
    CHECK(thyme_layout_remove_app(&loaded, 1, 0));
    CHECK(loaded.screens[1].app_count == 1);
    CHECK(strcmp(loaded.screens[1].app_ids[0], "messages") == 0);
    /* Save/load preserves free grid positions. */
    CHECK(thyme_layout_append_app(&loaded, 1, "terminal"));
    CHECK(thyme_layout_move_app_to_slot(&loaded, 1, 1, 3, 3));
    CHECK(thyme_layout_save(&loaded, err, sizeof(err)));
    thyme_layout_t reloaded;
    CHECK(thyme_layout_load(&reloaded, &theme, &apps, false, err, sizeof(err)));
    CHECK(reloaded.screens[1].app_count == 2);
    CHECK(reloaded.screens[1].app_col[1] == 3 && reloaded.screens[1].app_row[1] == 3);
    CHECK(thyme_layout_has_widget_id(&reloaded, 1, "org.example.demo"));
    custom_wi = thyme_layout_find_widget_id(&reloaded, 1, "org.example.demo");
    CHECK(custom_wi >= 0 && reloaded.screens[1].widget_col[custom_wi] == 2 &&
          reloaded.screens[1].widget_row[custom_wi] == 1);

    /* Landscape grid positions are stored separately from portrait. */
    reloaded.landscape = true;
    CHECK(thyme_layout_move_app_to_slot(&reloaded, 1, 1, 2, 4));
    int land_wi = thyme_layout_find_widget_id(&reloaded, 1, "org.example.demo");
    CHECK(land_wi >= 0 && thyme_layout_move_widget_to_slot(&reloaded, 1, land_wi, 1, 2));
    CHECK(thyme_layout_save(&reloaded, err, sizeof(err)));
    thyme_layout_t land;
    CHECK(thyme_layout_load(&land, &theme, &apps, true, err, sizeof(err)));
    CHECK(land.landscape == true);
    CHECK(thyme_layout_app_col(&land, &land.screens[1], 1) == 2);
    CHECK(thyme_layout_app_row(&land, &land.screens[1], 1) == 4);
    CHECK(thyme_layout_widget_col(&land, &land.screens[1], land_wi) == 1);
    CHECK(thyme_layout_widget_row(&land, &land.screens[1], land_wi) == 2);
    /* The portrait storage was not touched by the landscape edits. */
    CHECK(land.screens[1].app_col[1] == 3 && land.screens[1].app_row[1] == 3);
    CHECK(land.screens[1].widget_col[land_wi] == 2 &&
          land.screens[1].widget_row[land_wi] == 1);

    CHECK(thyme_layout_remove_app(&loaded, 1, 9) == false);
    CHECK(thyme_layout_remove_screen(&loaded, 1));
    CHECK(loaded.screen_count == 1);
    CHECK(thyme_layout_remove_screen(&loaded, 0) == false);

    if (failures) {
        fprintf(stderr, "%d launcher test(s) failed\n", failures);
        return 1;
    }
    printf("launcher tests passed\n");
    return 0;
}
