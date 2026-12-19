// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#include "net.h"

#include <sys/stat.h>

#include <cstdio>

namespace spark {

namespace {
std::string g_bundle;
}

void net_init(const std::string& spark_dir) {
    std::string p = spark_dir + "/cacert.pem";
    struct stat st{};
    g_bundle = stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0 ? p : "";
    std::fprintf(stderr, "spark: certificates: %s\n", g_bundle.empty() ? "the system's own (no spark/cacert.pem)"
                                                                         : "spark/cacert.pem");
}

const std::string& ca_bundle() { return g_bundle; }

void add_tls_args(std::vector<std::string>& args, bool insecure) {
    if (!g_bundle.empty()) {
        args.push_back("--cacert");
        args.push_back(g_bundle);
    } else if (insecure) {
        args.push_back("-k");
    }
}

std::mutex& env_lock() {
    static std::mutex m;
    return m;
}

}  // namespace spark
