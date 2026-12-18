// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "app.h"
#include "log.h"
#include "platform.h"

#ifdef SPARK_MISTER
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <csignal>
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

    spark::log_start(root + "/spark/spark.log");
    std::atexit(spark::log_stop);

#ifdef SPARK_MISTER
    if (!headless) {
        // One Spark at a time (autostart plus Scripts/spark.sh, say).
        // The newest one wins: a Spark left waiting in the background is
        // asked to hand the screen back and quit.
        int lock = open("/tmp/spark.lock", O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (lock < 0) {
            std::fprintf(stderr, "spark: can't open /tmp/spark.lock\n");
            return 1;
        }
        if (flock(lock, LOCK_EX | LOCK_NB) != 0) {
            char buf[32] = {};
            long pid = pread(lock, buf, sizeof buf - 1, 0) > 0 ? std::strtol(buf, nullptr, 10) : 0;
            std::fprintf(stderr, "spark: another Spark (pid %ld) is running; asking it to stop\n", pid);
            if (pid > 1) kill(pid_t(pid), SIGTERM);
            bool got = false;
            for (int i = 0; i < 50 && !got; ++i) {
                usleep(100000);
                got = flock(lock, LOCK_EX | LOCK_NB) == 0;
            }
            if (!got) {
                std::fprintf(stderr, "Spark is already running and didn't stop.\n");
                return 0;
            }
        }
        char buf[32];
        int n = std::snprintf(buf, sizeof buf, "%d\n", int(getpid()));
        if (ftruncate(lock, 0) == 0) (void)!pwrite(lock, buf, size_t(n), 0);
        struct sigaction sa {};
        sa.sa_handler = [](int) { spark::g_stop_requested = 1; };
        sigaction(SIGTERM, &sa, nullptr);
        sigaction(SIGINT, &sa, nullptr);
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
    int status;
    {
        spark::App app(*platform, fast || headless);
        status = app.run();
    }
    return status;
}
