#include "orient.h"

#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define ORIENT_I2C_DEV "/dev/i2c-0"
#define ORIENT_I2C_ADDR 0x18
#define ORIENT_I2C_SLAVE_FORCE 0x0706
#define LIS_REG_WHO_AM_I 0x0F
#define LIS_REG_CTRL1 0x20
#define LIS_REG_CTRL4 0x23
#define LIS_REG_OUT_X_L 0x28
#define LIS_WHO_AM_I_VAL 0x32

struct thyme_orient {
    int fd;
};

static void orient_ms(int ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

static int orient_write_reg(int fd, uint8_t reg, uint8_t val)
{
    uint8_t b[2] = {reg, val};
    return write(fd, b, sizeof(b)) == (ssize_t)sizeof(b) ? 0 : -1;
}

static int orient_read_regs(int fd, uint8_t reg, uint8_t *buf, size_t n)
{
    if (write(fd, &reg, 1) != 1) return -1;
    if (read(fd, buf, n) != (ssize_t)n) return -1;
    return 0;
}

static void orient_load_i2c_dev(void)
{
    pid_t pid = fork();
    if (pid == 0) {
        int devnull = open("/dev/null", O_RDWR);
        if (devnull >= 0) {
            dup2(devnull, STDIN_FILENO);
            dup2(devnull, STDOUT_FILENO);
            dup2(devnull, STDERR_FILENO);
            if (devnull > STDERR_FILENO) close(devnull);
        }
        execl("/bin/busybox", "busybox", "modprobe", "i2c-dev", (char *)NULL);
        _exit(127);
    }
    if (pid > 0) {
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    }
}

static int orient_open_i2c(void)
{
    int fd = -1;
    bool asked_modprobe = false;
    for (int i = 0; i < 12; i++) {
        fd = open(ORIENT_I2C_DEV, O_RDWR | O_CLOEXEC);
        if (fd >= 0) break;
        if (!asked_modprobe && access(ORIENT_I2C_DEV, F_OK) != 0) {
            asked_modprobe = true;
            orient_load_i2c_dev();
        }
        orient_ms(100);
    }
    if (fd < 0) return -1;
    if (ioctl(fd, ORIENT_I2C_SLAVE_FORCE, ORIENT_I2C_ADDR) < 0 &&
        ioctl(fd, I2C_SLAVE, ORIENT_I2C_ADDR) < 0) {
        close(fd);
        return -1;
    }
    uint8_t who = 0;
    if (orient_read_regs(fd, LIS_REG_WHO_AM_I, &who, 1) < 0 || who != LIS_WHO_AM_I_VAL) {
        close(fd);
        return -1;
    }
    /* Configure ourselves: BDU=1, little-endian (BLE=0), +/-2g, normal mode
     * 50 Hz with all axes enabled. The stock mainline IIO driver leaves the
     * chip's BLE bit set and mis-decodes its big-endian samples. */
    if (orient_write_reg(fd, LIS_REG_CTRL4, 0x80) < 0 ||
        orient_write_reg(fd, LIS_REG_CTRL1, 0x27) < 0) {
        close(fd);
        return -1;
    }
    orient_ms(60);
    return fd;
}

thyme_orient_t *thyme_orient_create(void)
{
    int fd = orient_open_i2c();
    if (fd < 0) return NULL;
    thyme_orient_t *o = calloc(1, sizeof(*o));
    if (!o) {
        close(fd);
        return NULL;
    }
    o->fd = fd;
    return o;
}

void thyme_orient_destroy(thyme_orient_t *o)
{
    if (!o) return;
    if (o->fd >= 0) close(o->fd);
    free(o);
}

bool thyme_orient_read(thyme_orient_t *o, int *x, int *y, int *z)
{
    if (!o || o->fd < 0) return false;
    uint8_t b[6];
    uint8_t reg = (uint8_t)(LIS_REG_OUT_X_L | 0x80);
    if (write(o->fd, &reg, 1) != 1) return false;
    if (read(o->fd, b, sizeof(b)) != (ssize_t)sizeof(b)) return false;
    int cx = (int16_t)(((uint16_t)b[1] << 8) | b[0]) / 16;
    int cy = (int16_t)(((uint16_t)b[3] << 8) | b[2]) / 16;
    int cz = (int16_t)(((uint16_t)b[5] << 8) | b[4]) / 16;
    /* Apply the Backflip mount matrix (same as stock Android axes):
     * board X = -chip Y, board Y = chip X, board Z = chip Z. */
    if (x) *x = -cy;
    if (y) *y = cx;
    if (z) *z = cz;
    return true;
}

int thyme_orient_rotation_from_xyz(int x, int y, int z)
{
    int ax = x < 0 ? -x : x;
    int ay = y < 0 ? -y : y;
    int az = z < 0 ? -z : z;
    (void)az;
    /* Truly flat: no in-plane gravity component to read; keep the current
     * orientation. The Backflip's keyboard/hinge props it by ~10 degrees in
     * landscape, so a small in-plane component still gives a stable axis. */
    int planar = ax > ay ? ax : ay;
    if (planar < 120) return -1;
    if (ax > ay) {
        /* Device rotated clockwise 90 (top edge to the right): gravity along -X. */
        return x < 0 ? 90 : 270;
    }
    /* Upright portrait: gravity along +Y; upside down along -Y. */
    return y >= 0 ? 0 : 180;
}
