// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// How curl checks the servers Spark talks to. Spark ships Mozilla's list of
// certificate authorities as spark/cacert.pem, so the check works even on a
// card whose Linux has no list of its own.
#pragma once

#include <string>
#include <vector>

namespace spark {

// Uses <spark_dir>/cacert.pem from now on, if it's there.
void net_init(const std::string& spark_dir);

// The certificate list Spark uses, or "" for curl's own.
const std::string& ca_bundle();

// Adds the certificate options to a curl command line. "insecure" (skip the
// check) is only honored when Spark has no list of its own, and is only ever
// asked for public downloads with nothing secret in them.
void add_tls_args(std::vector<std::string>& args, bool insecure);

}  // namespace spark
