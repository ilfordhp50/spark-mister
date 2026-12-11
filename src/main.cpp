// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "app.h"
#include "platform.h"

#ifdef SPARK_MISTER
#include <fcntl.h>
#include <sys/file.h>
#endif

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace spark {
#ifdef SPARK_MISTER
void mister_release_screen();
#endif
}  // namespace spark

static void usage() {
    std::printf(
        "Spark %s - a games-first front end for MiSTer FPGA\n\n"
        "  --root DIR         SD card root (default /media/fat)\n"
        "  --fast             skip the splash screen's minimum time\n"
#ifdef SPARK_MISTER
        "  --release          hand the screen back to MiSTer Main and exit (after a crash)\n"
#else
        "  --scale N          window scale (default 2)\n"
#endif
        "  --headless         no screen; use with --keys and --screenshot\n"
        "  --keys LIST        buttons to press, e.g. down,down,a,wait,shot:list.bmp\n"
        "  --screenshot FILE  save the screen as BMP when the keys are done\n",
        SPARK_VERSION);
}

int main(int argc, char** argv) {
    std::string root = "/media/fat", keys, shot;
    bool headless = false, fast = false;
    int scale = 2;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--root") root = next();
        else if (a == "--headless") headless = true;
        else if (a == "--keys") keys = next();
        else if (a == "--screenshot") shot = next();
        else if (a == "--scale") scale = std::max(1, std::atoi(next().c_str()));
        else if (a == "--fast") fast = true;
#ifdef SPARK_MISTER
        else if (a == "--release") {
            spark::mister_release_screen();
            return 0;
        }
#endif
        else if (a == "--version") {
            std::printf("%s\n", SPARK_VERSION);
            return 0;
        } else {
            usage();
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }

#ifdef SPARK_MISTER
    if (!headless) {
        // One Spark at a time (autostart plus Scripts/spark.sh, say).
        int lock = open("/tmp/spark.lock", O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) != 0) {
            std::fprintf(stderr, "Spark is already running.\n");
            return 0;
        }
    }
#endif

    std::unique_ptr<spark::Platform> platform;
    if (headless) platform = spark::make_headless_platform(keys, shot);
#ifdef SPARK_MISTER
    else platform = spark::make_mister_platform();
#else
    else platform = spark::make_desktop_platform(scale);
#endif
#ifdef SPARK_MISTER
    (void)scale;
#endif
    platform->root = root;

    std::string err;
    if (!platform->init(err)) {
        std::fprintf(stderr, "spark: %s\n", err.c_str());
        return 1;
    }
    std::fprintf(stderr, "spark %s started\n", SPARK_VERSION);
    spark::App app(*platform, fast || headless);
    return app.run();
}
