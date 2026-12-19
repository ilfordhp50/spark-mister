// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace spark {

// spark/launch.log: what happened each time a game or core was started.
// Kept apart from spark.log so one bad launch is easy to find and send.
// Over 256 KB it moves to launch.log.old and starts again.
void launch_log_init(const std::string& spark_dir);
void launch_log(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void launch_log_text(const std::string& prefix, const std::string& text);  // each line, indented

}  // namespace spark
