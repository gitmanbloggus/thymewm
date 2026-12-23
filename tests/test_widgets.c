#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "widgets.h"

static int failures;
#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                          \
        }                                                                        \
    } while (0)

static void write_file(const char *path, const char *body)
{
    FILE *f = fopen(path, "w");
    if (!f) { perror(path); return; }
    fputs(body, f);
    fclose(f);
}

int main(void)
{
    char root[] = "/tmp/thymewm-widgets-XXXXXX";
    if (!mkdtemp(root)) { perror("mkdtemp"); return 2; }
    char pkgdir[512], path[600];
    snprintf(pkgdir, sizeof(pkgdir), "%s/org.test.clock", root);
    mkdir(pkgdir, 0700);
    snprintf(path, sizeof(path), "%s/widget.json", pkgdir);
    write_file(path,
        "{\"schema\":1,\"id\":\"org.test.clock\",\"name\":\"Test Clock\","
        "\"version\":\"1.2\",\"author\":\"Tester\",\"size\":\"2,2\","
        "\"background\":\"#102030\",\"background_opacity\":75,\"radius\":12,"
        "\"border_color\":\"#33b5e5\",\"border_width\":1,"
        "\"open_app\":\"clock\","
        "\"elements\":["
        "{\"type\":\"text\",\"x\":5,\"y\":5,\"w\":90,\"h\":30,"
        "\"text\":\"{time:%H:%M} {battery} {charging}\",\"font_size\":20,\"align\":\"center\"},"
        "{\"type\":\"bar\",\"x\":10,\"y\":70,\"w\":80,\"h\":10,"
        "\"binding\":\"battery\",\"color\":\"#33b5e5\"},"
        "{\"type\":\"image\",\"x\":0,\"y\":0,\"w\":20,\"h\":20,"
        "\"src\":\"assets/icon.argb\",\"width\":2,\"height\":2}]}");

    thyme_widget_pkg_t pkg;
    char err[256] = "";
    CHECK(thyme_widget_load_package(pkgdir, &pkg, err, sizeof(err)));
    if (err[0]) fprintf(stderr, "load error: %s\n", err);
    CHECK(strcmp(pkg.id, "org.test.clock") == 0);
    CHECK(strcmp(pkg.name, "Test Clock") == 0);
    CHECK(pkg.w_cells == 2 && pkg.h_cells == 2);
    CHECK(pkg.background_opacity == 75 && pkg.radius == 12);
    CHECK(pkg.element_count == 3);
    CHECK(pkg.elements[0].type == THYME_WIDGET_EL_TEXT);
    CHECK(pkg.elements[0].align == 1);
    CHECK(pkg.elements[1].type == THYME_WIDGET_EL_BAR);
    CHECK(pkg.elements[1].binding == THYME_WIDGET_BIND_BATTERY);
    CHECK(pkg.elements[2].type == THYME_WIDGET_EL_IMAGE);
    CHECK(strcmp(pkg.elements[2].image_format, "argb8888") == 0);

    thyme_widget_state_t st;
    memset(&st, 0, sizeof(st));
    st.battery_present = true;
    st.battery_percent = 76;
    st.charging = true;
    st.volume = 55;
    st.wifi = true;
    char text[128];
    thyme_widget_format_text(&pkg.elements[0], &st, text, sizeof(text));
    CHECK(strstr(text, "76%") != NULL);
    CHECK(strstr(text, "Charging") != NULL);
    CHECK(strlen(text) > 5);
    CHECK(thyme_widget_bar_value(&pkg.elements[1], &st) == 76);

    /* Registry scan finds the package by id. */
    thyme_widget_registry_t reg;
    setenv("THYMEWM_WIDGET_DIRS", root, 1);
    CHECK(thyme_widget_registry_scan(&reg) == 1);
    CHECK(thyme_widget_find(&reg, "org.test.clock") != NULL);
    CHECK(thyme_widget_find(&reg, "nope") == NULL);
    unsetenv("THYMEWM_WIDGET_DIRS");

    /* Reject reserved ids, bad sizes and path traversal. */
    snprintf(path, sizeof(path), "%s/widget.json", pkgdir);
    write_file(path,
        "{\"schema\":1,\"id\":\"clock\",\"size\":\"2,2\",\"elements\":[]}");
    CHECK(!thyme_widget_load_package(pkgdir, &pkg, err, sizeof(err)));
    write_file(path,
        "{\"schema\":1,\"id\":\"org.test.bad\",\"size\":\"0,2\",\"elements\":[]}");
    CHECK(!thyme_widget_load_package(pkgdir, &pkg, err, sizeof(err)));
    write_file(path,
        "{\"schema\":1,\"id\":\"org.test.bad\",\"size\":\"2,2\",\"elements\":["
        "{\"type\":\"image\",\"src\":\"../secret.png\"}]}");
    CHECK(!thyme_widget_load_package(pkgdir, &pkg, err, sizeof(err)));

    if (failures) {
        fprintf(stderr, "%d widget test(s) failed\n", failures);
        return 1;
    }
    printf("widget tests passed\n");
    return 0;
}
