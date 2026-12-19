// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "launchlog.h"

#include <sys/stat.h>

#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <sstream>

namespace spark {
namespace {
std::string g_path;
constexpr long kMax = 256 * 1024;

void write_line(const std::string& line) {
    if (g_path.empty()) return;
    struct stat st{};
    if (stat(g_path.c_str(), &st) == 0 && st.st_size > kMax) std::rename(g_path.c_str(), (g_path + ".old").c_str());
    FILE* f = std::fopen(g_path.c_str(), "a");
    if (!f) return;
    char stamp[32];
    std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof stamp, "%Y-%m-%d %H:%M:%S", std::localtime(&now));
    std::fprintf(f, "[%s] %s\n", stamp, line.c_str());
    std::fclose(f);
}
}  // namespace

void launch_log_init(const std::string& spark_dir) { g_path = spark_dir.empty() ? "" : spark_dir + "/launch.log"; }

void launch_log(const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    write_line(buf);
}

void launch_log_text(const std::string& prefix, const std::string& text) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        for (char& c : line)
            if (c == '\t') c = ' ';
        write_line(prefix + line);
    }
}

}  // namespace spark
