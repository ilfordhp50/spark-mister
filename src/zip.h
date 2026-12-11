// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <vector>

namespace spark {

// Appends the file names inside the zip at `path` (folders skipped).
// Returns false if it is not a readable zip.
bool zip_list(const std::string& path, std::vector<std::string>& names, size_t max_entries = 20000);

}  // namespace spark
