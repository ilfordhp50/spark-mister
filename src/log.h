// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <atomic>
#include <string>
#include <vector>

namespace spark {

// Everything Spark writes to stderr goes through here: each line gets the
// time ("[02:14:07]", or "[+12.3s]" before the MiSTer knows the time), the
// last lines are kept for the upload page, and spark/spark.log starts again
// (the old part kept as spark.log.old) once it passes about 1 MB.
// `log_path` is the file stderr was sent to (spark/spark.log); it's only
// rotated when stderr really is that file.
void log_start(const std::string& log_path);
void log_stop();

// The last `n` lines, oldest first.
std::vector<std::string> log_tail(int n);

// Button presses are logged only when this is on (Settings > System >
// Detailed log, or the controller setup screen).
extern std::atomic<bool> g_log_keys;

}  // namespace spark
