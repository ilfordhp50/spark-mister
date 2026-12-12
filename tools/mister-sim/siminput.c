// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Test rig input: creates a USB-style keyboard and a gamepad with uinput and
// presses what it reads, one command per line, from a FIFO:
//   key N       tap keyboard key N (linux/input-event-codes.h)
//   pad N       tap gamepad button N (BTN_SOUTH = 304, BTN_EAST = 305, BTN_MODE = 316)
//   hat X Y     D-pad: -1/0/1 for each axis, held then centred
//   abs N V     move gamepad axis N to V (sticks 0..255, 128 = centre)
//   down/up key|pad N   press or release only
// Usage: siminput FIFO
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void emit(int fd, int type, int code, int value) {
    struct input_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type = type;
    ev.code = code;
    ev.value = value;
    if (write(fd, &ev, sizeof ev) != sizeof ev) perror("siminput: write");
}

static void syn(int fd) { emit(fd, EV_SYN, SYN_REPORT, 0); }

static int make_dev(const char* name, int vendor, int product, int pad) {
    int fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (fd < 0) { perror("siminput: /dev/uinput"); exit(1); }
    ioctl(fd, UI_SET_EVBIT, EV_KEY);
    if (pad) {
        for (int b = BTN_SOUTH; b <= BTN_THUMBR; ++b) ioctl(fd, UI_SET_KEYBIT, b);
        ioctl(fd, UI_SET_EVBIT, EV_ABS);
        // Like an 8BitDo Pro 2 in D-input mode: left stick on X/Y, right
        // stick on Z/RZ (resting in the middle), D-pad on the hat.
        int axes[] = {ABS_Z, ABS_RZ, ABS_X, ABS_Y, ABS_HAT0X, ABS_HAT0Y};
        for (int i = 0; i < 6; ++i) {
            int stick = i < 4;
            ioctl(fd, UI_SET_ABSBIT, axes[i]);
            struct uinput_abs_setup a;
            memset(&a, 0, sizeof a);
            a.code = axes[i];
            a.absinfo.minimum = stick ? 0 : -1;
            a.absinfo.maximum = stick ? 255 : 1;
            a.absinfo.value = stick ? 128 : 0;
            ioctl(fd, UI_ABS_SETUP, &a);
        }
    } else {
        ioctl(fd, UI_SET_EVBIT, EV_REP);
        for (int k = 1; k < 249; ++k) ioctl(fd, UI_SET_KEYBIT, k);
    }
    struct uinput_setup us;
    memset(&us, 0, sizeof us);
    us.id.bustype = BUS_USB;
    us.id.vendor = vendor;
    us.id.product = product;
    snprintf(us.name, sizeof us.name, "%s", name);
    ioctl(fd, UI_DEV_SETUP, &us);
    if (ioctl(fd, UI_DEV_CREATE) < 0) { perror("siminput: UI_DEV_CREATE"); exit(1); }
    return fd;
}

int main(int argc, char** argv) {
    if (argc < 2) { fprintf(stderr, "usage: siminput FIFO\n"); return 2; }
    int kbd = make_dev("Sim Keyboard", 0x1234, 0x0001, 0);
    int pad = make_dev("Sim Pad", 0x1234, 0x0002, 1);
    mkfifo(argv[1], 0666);
    fprintf(stderr, "siminput: ready on %s\n", argv[1]);
    for (;;) {
        FILE* f = fopen(argv[1], "r");
        if (!f) { perror("siminput: fifo"); return 1; }
        char line[128];
        while (fgets(line, sizeof line, f)) {
            char what[16] = "", dev[16] = "";
            int a = 0, b = 0;
            if (sscanf(line, "abs %d %d", &a, &b) == 2) {
                emit(pad, EV_ABS, a, b); syn(pad);
            } else if (sscanf(line, "hat %d %d", &a, &b) == 2) {
                emit(pad, EV_ABS, ABS_HAT0X, a); emit(pad, EV_ABS, ABS_HAT0Y, b); syn(pad);
                usleep(120000);
                emit(pad, EV_ABS, ABS_HAT0X, 0); emit(pad, EV_ABS, ABS_HAT0Y, 0); syn(pad);
            } else if (sscanf(line, "%15s %15s %d", what, dev, &a) == 3 &&
                       (!strcmp(what, "down") || !strcmp(what, "up"))) {
                int fd = !strcmp(dev, "pad") ? pad : kbd;
                emit(fd, EV_KEY, a, !strcmp(what, "down")); syn(fd);
            } else if (sscanf(line, "%15s %d", what, &a) == 2 && (!strcmp(what, "key") || !strcmp(what, "pad"))) {
                int fd = !strcmp(what, "pad") ? pad : kbd;
                emit(fd, EV_KEY, a, 1); syn(fd);
                usleep(120000);
                emit(fd, EV_KEY, a, 0); syn(fd);
            } else if (line[0] != '\n') {
                fprintf(stderr, "siminput: ? %s", line);
            }
            usleep(50000);
        }
        fclose(f);
    }
}
