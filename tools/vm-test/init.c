/* Minimal PID 1 for a ThymeWM test initramfs on QEMU versatilepb.
 * The blmobile qemu-arm kernel has no devtmpfs/tmpfs, so create the few
 * device nodes we need by hand, then exec the direct-fb ThymeWM shell.
 * Built for ARMv5TE with the blmobile musl cross compiler. */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/types.h>
#include <unistd.h>

static void node(const char *path, mode_t mode, int major, int minor)
{
    if (mknod(path, mode, makedev(major, minor)) != 0 && errno != EEXIST) {
        fprintf(stderr, "init: mknod %s: %s\n", path, strerror(errno));
    }
    chmod(path, 0666);
}

int main(void)
{
    mkdir("/dev", 0755);
    mkdir("/dev/input", 0755);
    mkdir("/proc", 0555);
    mkdir("/sys", 0555);
    mkdir("/root", 0700);

    node("/dev/console", S_IFCHR, 5, 1);
    node("/dev/null", S_IFCHR, 1, 3);
    node("/dev/zero", S_IFCHR, 1, 5);
    node("/dev/tty", S_IFCHR, 5, 0);
    node("/dev/tty0", S_IFCHR, 4, 0);
    node("/dev/tty1", S_IFCHR, 4, 1);
    node("/dev/tty2", S_IFCHR, 4, 2);
    node("/dev/ttyAMA0", S_IFCHR, 204, 64);
    node("/dev/fb0", S_IFCHR, 29, 0);
    node("/dev/input/event0", S_IFCHR, 13, 64);
    node("/dev/input/event1", S_IFCHR, 13, 65);
    node("/dev/input/event2", S_IFCHR, 13, 66);
    node("/dev/input/event3", S_IFCHR, 13, 67);

    mount("proc", "/proc", "proc", 0, NULL);
    mount("sysfs", "/sys", "sysfs", 0, NULL);

    setenv("HOME", "/root", 1);
    setenv("XDG_CONFIG_HOME", "/root/.config", 1);
    setenv("XDG_DATA_HOME", "/root/.local/share", 1);

    const char *argv[] = {
        "/usr/bin/thymewm",
        "--fbdev", "/dev/fb0",
        "--fb-keys", "/dev/input/event0",
        "--fb-touch", "/dev/input/event1",
        "--fb-rotate", "0",
        NULL,
    };
    execv(argv[0], (char *const *)argv);

    fprintf(stderr, "init: exec %s: %s\n", argv[0], strerror(errno));
    for (;;) sleep(3600);
    return 0;
}
