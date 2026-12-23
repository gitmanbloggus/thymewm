#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "apps.h"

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
    char dir[] = "/tmp/thymewm-apps-XXXXXX";
    if (!mkdtemp(dir)) {
        perror("mkdtemp");
        exit(2);
    }
    write_text(dir, "apps.json", json);
    char path[1024];
    snprintf(path, sizeof(path), "%s/apps.json", dir);
    thyme_apps_t apps;
    char err[512] = "";
    if (thyme_apps_load(path, &apps, err, sizeof(err))) {
        fprintf(stderr, "FAIL: expected error for %s\n", what);
        failures++;
    } else if (err[0] == '\0' || apps.count != 0) {
        fprintf(stderr, "FAIL: bad error/state for %s\n", what);
        failures++;
    }
}

int main(void)
{
    thyme_apps_t apps;
    char err[512] = "";
    CHECK(thyme_apps_load(THYMEWM_DEFAULT_APPS_FILE, &apps, err, sizeof(err)));
    CHECK(apps.count == 4);
    if (apps.count == 4) {
        CHECK(strcmp(apps.apps[0].id, "about") == 0);
        CHECK(strcmp(apps.apps[0].name, "About") == 0);
        CHECK(strcmp(apps.apps[0].icon, "star") == 0);
        CHECK(apps.apps[0].home && apps.apps[0].dock);
        CHECK(strcmp(apps.apps[1].id, "themes") == 0 && apps.apps[1].home && apps.apps[1].dock);
        CHECK(strcmp(apps.apps[2].id, "settings") == 0 && apps.apps[2].home && apps.apps[2].dock);
        CHECK(strcmp(apps.apps[3].id, "terminal") == 0 && apps.apps[3].home && apps.apps[3].dock);
        CHECK(apps.apps[3].glyph[0] == '>' && apps.apps[3].glyph[1] == '_');
        CHECK(!apps.apps[0].has_exec && !apps.apps[3].has_exec);
    }

    char dir[] = "/tmp/thymewm-apps-XXXXXX";
    if (!mkdtemp(dir)) return 2;
    write_text(dir, "apps.json",
               "{\"apps\":[{\"id\":\"a\",\"exec\":[\"/bin/true\",\"one\"]},"
               "{\"id\":\"b\",\"name\":\"Bee\",\"exec\":[\"x\"],\"home\":false}]}");
    char path[1024];
    snprintf(path, sizeof(path), "%s/apps.json", dir);
    thyme_apps_t a;
    CHECK(thyme_apps_load(path, &a, err, sizeof(err)));
    CHECK(a.count == 2);
    CHECK(strcmp(a.apps[0].name, "a") == 0);   /* name falls back to id */
    CHECK(strcmp(a.apps[0].glyph, "A") == 0);  /* glyph falls back to name[0] (uppercased) */
    CHECK(!a.apps[0].has_color && !a.apps[0].dock);
    CHECK(a.apps[0].home);                     /* home defaults to true */
    CHECK(!a.apps[1].home);

    expect_bad("[]", "top-level array");
    expect_bad("{\"apps\":{}}", "apps not array");
    expect_bad("{\"apps\":[{\"name\":\"No Id\",\"exec\":[\"x\"]}]}", "missing id");
    expect_bad("{\"apps\":[{\"id\":\"x\"}]}", "missing exec");
    expect_bad("{\"apps\":[{\"id\":\"x\",\"exec\":[]}]}", "empty exec");
    expect_bad("{\"apps\":[{\"id\":\"x\",\"exec\":[1]}]}", "non-string exec");
    expect_bad("{\"apps\":[{\"id\":\"x\",\"exec\":[\"x\"],\"color\":\"#12\"}]}", "bad colour");
    expect_bad("{\"apps\":[{\"id\":\"x\",\"exec\":[\"x\"],\"dock\":\"yes\"}]}", "bad bool");
    expect_bad("{\"apps\":[{\"id\":\"x\",\"exec\":[\"x\"],\"home\":\"yes\"}]}", "bad home bool");

    /* --- .desktop discovery + placement overrides ----------------------- */
    char tdir[] = "/tmp/thymewm-desktop-XXXXXX";
    if (!mkdtemp(tdir)) return 2;
    char ddir[1024], cfgpath[1024], badcfg[1024], envval[1100];
    snprintf(ddir, sizeof(ddir), "%s/apps", tdir);
    if (mkdir(ddir, 0755) != 0) return 2;
    write_text(ddir, "foo.desktop",
               "[Desktop Entry]\nType=Application\nName=Foo Viewer\n"
               "Exec=foo %U --title \"Hello World\"\nIcon=fooicon\n");
    write_text(ddir, "bar.desktop",
               "[Desktop Entry]\nType=Application\nName=Bar\nExec=bar\nTerminal=true\n");
    write_text(ddir, "hidden.desktop",
               "[Desktop Entry]\nType=Application\nName=Hidden\nExec=hidden\nNoDisplay=true\n");
    write_text(ddir, "notapp.desktop",
               "[Desktop Entry]\nType=Link\nName=Link\nURL=https://example.com\n");
    snprintf(cfgpath, sizeof(cfgpath), "%s/apps.json", tdir);
    FILE *cf = fopen(cfgpath, "wb");
    if (!cf) return 2;
    fputs("{\"apps\":["
          "{\"id\":\"manual\",\"name\":\"Manual\",\"exec\":[\"manual\"],\"home\":true},"
          "{\"id\":\"foo\",\"name\":\"Foo Placed\",\"home\":true,\"dock\":true,\"icon\":\"browser\"},"
          "{\"id\":\"bar\",\"icon\":\"gear\"},"
          "{\"id\":\"override\",\"icon\":\"\",\"color\":\"#112233\",\"dock\":false}"
          "]}", cf);
    fclose(cf);
    write_text(ddir, "override.desktop",
               "[Desktop Entry]\nType=Application\nName=Over\nExec=over\nIcon=overicon\n");
    snprintf(envval, sizeof(envval), "%s", ddir);
    setenv("THYMEWM_DESKTOP_DIRS", envval, 1);
    thyme_apps_t full;
    err[0] = '\0';
    CHECK(thyme_apps_load_full(cfgpath, &full, err, sizeof(err)));
    if (err[0] != '\0') fprintf(stderr, "load_full error: %s\n", err);
    CHECK(full.count == 4);
    if (full.count == 4) {
        CHECK(strcmp(full.apps[0].id, "manual") == 0 && full.apps[0].home);
        CHECK(strcmp(full.apps[1].id, "bar") == 0 && strcmp(full.apps[1].name, "Bar") == 0);
        CHECK(full.apps[1].argc == 3 && strcmp(full.apps[1].exec[0], "xterm") == 0 &&
              strcmp(full.apps[1].exec[1], "-e") == 0 && strcmp(full.apps[1].exec[2], "bar") == 0);
        CHECK(strcmp(full.apps[1].icon, "gear") == 0 && !full.apps[1].home && !full.apps[1].dock);
        CHECK(strcmp(full.apps[2].id, "foo") == 0 && strcmp(full.apps[2].name, "Foo Placed") == 0);
        CHECK(strcmp(full.apps[2].icon, "browser") == 0 && full.apps[2].home && full.apps[2].dock);
        CHECK(full.apps[2].argc == 3 && strcmp(full.apps[2].exec[0], "foo") == 0 &&
              strcmp(full.apps[2].exec[1], "--title") == 0 && strcmp(full.apps[2].exec[2], "Hello World") == 0);
        CHECK(strcmp(full.apps[3].id, "override") == 0 && strcmp(full.apps[3].name, "Over") == 0);
        CHECK(full.apps[3].icon[0] == '\0' && full.apps[3].has_color && full.apps[3].color.r == 0x11);
        CHECK(!full.apps[3].dock && !full.apps[3].home);
    }

    snprintf(badcfg, sizeof(badcfg), "%s/bad.json", tdir);
    FILE *bf = fopen(badcfg, "wb");
    if (!bf) return 2;
    fputs("{\"apps\":[{\"id\":\"no-such-desktop-app\",\"home\":true}]}", bf);
    fclose(bf);
    err[0] = '\0';
    CHECK(!thyme_apps_load_full(badcfg, &full, err, sizeof(err)));
    CHECK(strstr(err, ".desktop") != NULL);

    /* .desktop custom fullscreen key + per-app mode overrides + generation. */
    write_text(ddir, "fs.desktop",
               "[Desktop Entry]\nType=Application\nName=Fullscreen App\n"
               "Exec=fsapp\nX-ThymeWM-Fullscreen=true\n");
    err[0] = '\0';
    CHECK(thyme_apps_load_full(cfgpath, &full, err, sizeof(err)));
    CHECK(full.count == 5);
    int fs_i = -1, manual_i = -1;
    for (int i = 0; i < full.count; i++) {
        if (strcmp(full.apps[i].id, "fs") == 0) fs_i = i;
        if (strcmp(full.apps[i].id, "manual") == 0) manual_i = i;
    }
    CHECK(fs_i >= 0 && full.apps[fs_i].fullscreen && full.apps[fs_i].has_desktop);
    CHECK(fs_i >= 0 && strstr(full.apps[fs_i].desktop_path, "fs.desktop") != NULL);
    CHECK(manual_i >= 0 && !full.apps[manual_i].has_desktop);
    if (manual_i >= 0) {
        char cdir[1024], ddir_out[1024];
        snprintf(cdir, sizeof(cdir), "%s/cfg", tdir);
        if (mkdir(cdir, 0755) != 0) return 2;
        snprintf(ddir_out, sizeof(ddir_out), "%s/data", tdir);
        if (mkdir(ddir_out, 0755) != 0) return 2;
        setenv("XDG_CONFIG_HOME", cdir, 1);
        setenv("XDG_DATA_HOME", ddir_out, 1);
        full.apps[manual_i].fullscreen = true;
        full.apps[manual_i].has_fullscreen = true;
        full.apps[manual_i].dock = false;
        full.apps[manual_i].has_dock_override = true;
        CHECK(thyme_apps_save_modes(&full, err, sizeof(err)));
        full.apps[manual_i].fullscreen = false;
        full.apps[manual_i].dock = true;
        thyme_apps_load_modes(&full);
        CHECK(full.apps[manual_i].fullscreen);
        CHECK(!full.apps[manual_i].dock && full.apps[manual_i].has_dock_override);
        char made[512] = "";
        CHECK(thyme_apps_create_desktop(&full.apps[manual_i], made, sizeof(made), err, sizeof(err)));
        CHECK(full.apps[manual_i].has_desktop && strstr(made, "manual.desktop") != NULL);
        FILE *mf = fopen(made, "rb");
        CHECK(mf != NULL);
        if (mf) {
            char buf[1024];
            size_t n = fread(buf, 1, sizeof(buf) - 1, mf);
            buf[n] = '\0';
            fclose(mf);
            CHECK(strstr(buf, "Name=Manual") != NULL);
            CHECK(strstr(buf, "Exec=manual") != NULL);
            CHECK(strstr(buf, "X-ThymeWM-Fullscreen=true") != NULL);
        }
        char cfgfile[1200];
        snprintf(cfgfile, sizeof(cfgfile), "%s/thymewm/apps.conf", cdir);
        CHECK(access(cfgfile, R_OK) == 0);
        unsetenv("XDG_CONFIG_HOME");
        unsetenv("XDG_DATA_HOME");
    }
    unsetenv("THYMEWM_DESKTOP_DIRS");

    if (failures) {
        fprintf(stderr, "%d apps test(s) failed\n", failures);
        return 1;
    }
    printf("apps tests passed\n");
    return 0;
}
