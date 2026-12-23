#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "theme.h"

static int failures;

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static void write_text(const char *dir, const char *name, const char *text)
{
    char path[1024];
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    FILE *f = fopen(path, "wb");
    if (!f) {
        perror(path);
        exit(2);
    }
    fwrite(text, 1, strlen(text), f);
    fclose(f);
}

static void expect_bad(const char *json, const char *what)
{
    char dir[] = "/tmp/thymewm-theme-XXXXXX";
    if (!mkdtemp(dir)) {
        perror("mkdtemp");
        exit(2);
    }
    write_text(dir, "theme.json", json);
    thyme_theme_t t;
    char err[512] = "";
    bool ok = thyme_theme_load(dir, &t, err, sizeof(err));
    if (ok) {
        fprintf(stderr, "FAIL: expected error for %s, but load succeeded\n", what);
        failures++;
    } else if (err[0] == '\0') {
        fprintf(stderr, "FAIL: empty error message for %s\n", what);
        failures++;
    }
}

int main(void)
{
    /* --- built-in defaults (no packaged fallback theme) ------------------ */
    thyme_theme_t t;
    char err[512] = "";
    thyme_theme_defaults(&t);
    CHECK(strcmp(t.id, "default") == 0);
    CHECK(strcmp(t.name, "ThymeWM Default") == 0);
    CHECK(t.status.visible && t.status.height == 24);
    CHECK(strcmp(t.status.clock_format, "%H:%M") == 0);
    CHECK(t.dock.visible && t.dock.height == 58 && t.dock.capacity == 4);
    CHECK(t.dock.floating && t.dock.home_button && t.dock.tasks_button);
    CHECK(strcmp(t.dock.center_action, "none") == 0);
    CHECK(t.launcher.columns == 4 && t.launcher.style == THYME_LAUNCHER_TILE);
    CHECK(t.wallpaper.type == THYME_WALLPAPER_GRADIENT);
    CHECK(t.wallpaper.top.r == 0x0b && t.wallpaper.bottom.b == 0x4a);
    CHECK(t.window_margin == 0);
    CHECK(t.image_count == 0 && t.icon_count == 0 && t.widget_count == 0);

    /* --- generated Crazy Home Lite package ------------------------------ */
    thyme_theme_t crazy;
    err[0] = '\0';
    CHECK(thyme_theme_load(THYMEWM_CRAZYHOME_THEME_DIR, &crazy, err, sizeof(err)));
    if (err[0] != '\0') fprintf(stderr, "crazyhome-lite load error: %s\n", err);
    if (crazy.image_count > 0) {
        CHECK(crazy.icon_count == 37);
        CHECK(crazy.image_count == 9);
        CHECK(crazy.widget_count == 1);
        CHECK(crazy.launcher.style == THYME_LAUNCHER_ICONS && crazy.launcher.icon_size == 48);
        CHECK(!crazy.dock.tasks_button && !crazy.dock.home_button);
        CHECK(strcmp(crazy.dock.center_action, "apps") == 0);
        CHECK(crazy.dock.app_slots == 4);
        CHECK(crazy.nav_bar.visible && crazy.nav_bar.height == 34);
        CHECK(crazy.editor.style == THYME_EDITOR_CAROUSEL);
        CHECK(crazy.editor.pullback && crazy.editor.orbit && crazy.editor.blur_background);
        CHECK(crazy.editor.panel_pop && crazy.editor.background_dim == 30);
        CHECK(crazy.editor.wrap);
        CHECK(thyme_theme_find_image(&crazy, "nav_home") != NULL);
        CHECK(thyme_theme_find_image(&crazy, "nav_back") != NULL);
        CHECK(thyme_theme_find_image(&crazy, "nav_recent") != NULL);
        CHECK(strcmp(crazy.dock.background_image, "dock_bg") == 0);
        CHECK(crazy.wallpaper.type == THYME_WALLPAPER_IMAGE);
        CHECK(crazy.widgets[0].type == THYME_WIDGET_CLOCK &&
              crazy.widgets[0].w_cells == 3 && crazy.widgets[0].h_cells == 3);
        CHECK(thyme_theme_find_image(&crazy, "dock_bg") != NULL);
        CHECK(thyme_theme_find_image(&crazy, "dock_bg")->format == THYME_IMAGE_ARGB8888);
        CHECK(thyme_theme_find_image(&crazy, "clock_dial") != NULL);
        CHECK(thyme_theme_find_icon(&crazy, "clock") != NULL);
        CHECK(thyme_theme_find_icon(&crazy, "browser") != NULL);
        CHECK(thyme_theme_find_icon(&crazy, "no-such-icon") == NULL);
    }

    /* --- colour parser -------------------------------------------------- */
    thyme_color_t c;
    CHECK(thyme_color_parse("#abc", &c) && c.r == 0xaa && c.g == 0xbb && c.b == 0xcc);
    CHECK(thyme_color_parse("#123456", &c) && c.r == 0x12 && c.g == 0x34 && c.b == 0x56);
    CHECK(!thyme_color_parse("#12345", &c));
    CHECK(!thyme_color_parse("123456", &c));
    CHECK(!thyme_color_parse("#gggggg", &c));
    CHECK(!thyme_color_parse("#11223344", &c));

    /* --- overrides and inheritance ------------------------------------- */
    char dir[] = "/tmp/thymewm-theme-XXXXXX";
    if (!mkdtemp(dir)) {
        perror("mkdtemp");
        return 2;
    }
    write_text(dir, "theme.json",
               "{\n"
               "  \"schema\": 1,\n"
               "  \"id\": \"test\",\n"
               "  \"name\": \"Test Theme\",\n"
               "  \"palette\": { \"background\": \"#010203\", \"background_end\": \"#a0b0c0\",\n"
               "                 \"accent\": \"#ff0000\", \"surface\": \"#111111\" },\n"
               "  \"status_bar\": { \"height\": 999, \"clock_align\": \"right\",\n"
               "                   \"clock_format\": \"%I:%M %p\" },\n"
               "  \"dock\": { \"visible\": false, \"capacity\": 0, \"floating\": false, \"tasks_button\": false },\n"
               "  \"launcher\": { \"columns\": 99, \"tile_style\": \"bare\", \"tile_opacity\": 5 },\n"
               "  \"editor\": { \"wrap\": true },\n"
               "  \"window\": { \"margin\": 8 },\n"
               "  \"motion\": { \"enabled\": false, \"duration_ms\": 500 }\n"
               "}\n");
    thyme_theme_t o;
    CHECK(thyme_theme_load(dir, &o, err, sizeof(err)));
    CHECK(strcmp(o.id, "test") == 0);
    CHECK(strcmp(o.name, "Test Theme") == 0);
    CHECK(o.palette.background.r == 0x01 && o.palette.background_end.b == 0xc0);
    CHECK(o.wallpaper.top.r == 0x01 && o.wallpaper.bottom.b == 0xc0); /* follows palette */
    CHECK(o.status.text.r == 0xdc);                                  /* default kept */
    CHECK(o.launcher.tile.r == 0x11);                                /* follows palette.surface */
    CHECK(o.dock.accent.r == 0xff);                                  /* follows palette.accent */
    CHECK(o.status.height == 96);                                    /* clamped */
    CHECK(o.status.clock_right);
    CHECK(strcmp(o.status.clock_format, "%I:%M %p") == 0);
    CHECK(!o.dock.visible && !o.dock.floating && o.dock.capacity == 1); /* clamped min 1 */
    CHECK(o.launcher.columns == 6);                                     /* clamped */
    CHECK(o.launcher.style == THYME_LAUNCHER_BARE && o.launcher.tile_opacity == 5);
    CHECK(o.dock.capacity == 1 && !o.dock.tasks_button);                /* default capacity clamp */
    CHECK(o.window_margin == 8);
    CHECK(o.editor.wrap);
    CHECK(!o.motion_enabled && o.motion_duration_ms == 0);

    /* --- image wallpaper validation ------------------------------------ */
    char wdir[] = "/tmp/thymewm-wall-XXXXXX";
    if (!mkdtemp(wdir)) {
        perror("mkdtemp");
        return 2;
    }
    char img[1100];
    snprintf(img, sizeof(img), "%s/bg.rgb565", wdir);
    FILE *f = fopen(img, "wb");
    if (!f) return 2;
    unsigned char pixels[2 * 2 * 2] = {0};
    fwrite(pixels, 1, sizeof(pixels), f);
    fclose(f);
    char json[1024];
    snprintf(json, sizeof(json),
             "{\"schema\":1,\"id\":\"img\",\"name\":\"Img\",\"wallpaper\":{\"type\":\"image\","
             "\"image\":\"bg.rgb565\",\"width\":2,\"height\":2}}");
    write_text(wdir, "theme.json", json);
    thyme_theme_t w;
    CHECK(thyme_theme_load(wdir, &w, err, sizeof(err)));
    CHECK(w.wallpaper.type == THYME_WALLPAPER_IMAGE && w.wallpaper.image_width == 2);
    CHECK(strstr(w.wallpaper.image_path, "bg.rgb565") != NULL);

    /* --- raw image assets, icon pack, widgets --------------------------- */
    char adir[] = "/tmp/thymewm-assets-XXXXXX";
    if (!mkdtemp(adir)) {
        perror("mkdtemp");
        return 2;
    }
    char apath[1100];
    snprintf(apath, sizeof(apath), "%s/icon.argb", adir);
    f = fopen(apath, "wb");
    if (!f) return 2;
    unsigned char argb[2 * 2 * 4] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    fwrite(argb, 1, sizeof(argb), f);
    fclose(f);
    snprintf(apath, sizeof(apath), "%s/bg.rgb565", adir);
    f = fopen(apath, "wb");
    if (!f) return 2;
    fwrite(pixels, 1, sizeof(pixels), f);
    fclose(f);
    write_text(adir, "theme.json",
               "{\"schema\":1,\"id\":\"assets\",\"name\":\"Assets\","
               "\"images\":{\"dock_bg\":{\"image\":\"bg.rgb565\",\"width\":2,\"height\":2,\"format\":\"rgb565\"},"
               "\"clock_dial\":{\"image\":\"icon.argb\",\"width\":2,\"height\":2}},"
               "\"icons\":{\"clock\":{\"image\":\"icon.argb\",\"width\":2,\"height\":2}},"
               "\"dock\":{\"tasks_button\":false,\"background_image\":\"dock_bg\",\"center_action\":\"apps\","
               "\"center_image\":\"dock_bg\",\"app_slots\":2,\"icon_size\":48,\"center_lift\":12},"
               "\"launcher\":{\"tile_style\":\"icons\",\"icon_size\":48,\"cell_height\":76},"
               "\"widgets\":[{\"type\":\"clock\",\"size\":146,\"second_color\":\"#b6e33a\"},"
               "{\"type\":\"search\",\"size\":\"4,1\",\"radius\":17}]}");
    thyme_theme_t a;
    err[0] = '\0';
    CHECK(thyme_theme_load(adir, &a, err, sizeof(err)));
    if (err[0] != '\0') fprintf(stderr, "assets theme error: %s\n", err);
    CHECK(a.image_count == 2 && a.icon_count == 1 && a.widget_count == 2);
    CHECK(a.dock.icon_size == 48 && a.dock.center_lift == 12 && a.dock.app_slots == 2);
    CHECK(a.launcher.style == THYME_LAUNCHER_ICONS && a.launcher.cell_height == 76);
    CHECK(a.widgets[0].second_color.r == 0xb6 && a.widgets[0].second_color.g == 0xe3);
    CHECK(a.widgets[0].w_cells == 0 && a.widgets[0].size == 146);
    CHECK(a.widgets[1].w_cells == 4 && a.widgets[1].h_cells == 1);
    CHECK(thyme_theme_find_image(&a, "dock_bg") && thyme_theme_find_image(&a, "dock_bg")->format == THYME_IMAGE_RGB565);
    CHECK(thyme_theme_find_image(&a, "clock_dial") && thyme_theme_find_image(&a, "clock_dial")->format == THYME_IMAGE_ARGB8888);
    CHECK(thyme_theme_find_icon(&a, "clock") != NULL && thyme_theme_find_icon(&a, "clock")->width == 2);
    CHECK(thyme_theme_find_icon(&a, "nope") == NULL);

    /* --- rejection cases ------------------------------------------------ */
    expect_bad("{ this is not json", "malformed JSON");
    expect_bad("{\"id\":\"x\"}", "missing schema");
    expect_bad("{\"schema\":2,\"id\":\"x\"}", "unsupported schema");
    expect_bad("{\"schema\":1,\"palette\":{\"accent\":\"blue\"}}", "bad colour");
    expect_bad("{\"schema\":1,\"status_bar\":{\"visible\":\"yes\"}}", "bad bool");
    expect_bad("{\"schema\":1,\"wallpaper\":{\"type\":\"image\",\"image\":\"../x\",\"width\":2,\"height\":2}}",
               "path traversal wallpaper");
    expect_bad("{\"schema\":1,\"wallpaper\":{\"type\":\"image\",\"image\":\"missing.rgb565\",\"width\":2,\"height\":2}}",
               "missing wallpaper image");
    expect_bad("{\"schema\":1,\"wallpaper\":{\"type\":\"image\",\"image\":\"bg.rgb565\",\"width\":3,\"height\":2}}",
               "wallpaper size mismatch");
    expect_bad("{\"schema\":1,\"dock\":{\"background_image\":\"missing\"}}", "unknown dock image ref");
    expect_bad("{\"schema\":1,\"widgets\":[{\"type\":\"weather\"}]}", "unknown widget type");
    expect_bad("{\"schema\":1,\"widgets\":[{\"type\":\"clock\"},{\"type\":\"clock\"}]}", "duplicate clock widget");
    expect_bad("{\"schema\":1,\"widgets\":[{\"type\":\"clock\",\"size\":\"0,3\"}]}", "icon cells");
    expect_bad("{\"schema\":1,\"icons\":{\"bad\":{\"image\":\"../x\",\"width\":2,\"height\":2}}}",
               "path traversal icon");

    /* --- APK gets a helpful error, not a crash ------------------------- */
    char apk[] = "/tmp/thymewm-apk-XXXXXX.apk";
    int fd = mkstemps(apk, 4);
    if (fd >= 0) close(fd);
    CHECK(!thyme_theme_load(apk, &t, err, sizeof(err)));
    CHECK(strstr(err, "APK") != NULL);

    if (failures) {
        fprintf(stderr, "%d theme test(s) failed\n", failures);
        return 1;
    }
    printf("theme tests passed\n");
    return 0;
}
