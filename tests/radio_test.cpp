// Spark - a games-first front end for MiSTer FPGA
// Copyright (C) 2026 Casey (ilfordhp50)
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The radio's stream handling, without a network: song titles, and taking
// the metadata out of the audio however the reads are split.
#include "../src/radio.h"

#include <cstdio>
#include <string>
#include <vector>

using spark::Radio;

static int failed = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failed;
    }
}

int main() {
    check(Radio::stream_title("StreamTitle='Jun Ishikawa - Green Greens';StreamUrl='';") == "Jun Ishikawa - Green Greens",
          "title");
    check(Radio::stream_title("StreamTitle='It's a title';") == "It's a title", "title with an apostrophe");
    check(Radio::stream_title("StreamUrl='x';").empty(), "no title");
    check(Radio::stream_title("StreamTitle=' - ';").empty(), "a blank title");

    // A stream: 10 bytes of audio, a metadata block, 10 more, an empty block, 10 more.
    std::string meta = "StreamTitle='A - B';";
    std::string block = meta;
    block.resize(32, '\0');
    std::string stream = std::string(10, 'a') + std::string(1, char(2)) + block + std::string(10, 'b') +
                         std::string(1, char(0)) + std::string(10, 'c');
    for (size_t step : {size_t(1), size_t(3), size_t(7), size_t(100)}) {
        Radio::IcyState st;
        st.metaint = st.left = 10;
        std::string audio;
        std::vector<std::string> metas;
        for (size_t i = 0; i < stream.size(); i += step)
            Radio::deicy(st, stream.data() + i, std::min(step, stream.size() - i), audio, metas);
        check(audio == std::string(10, 'a') + std::string(10, 'b') + std::string(10, 'c'), "audio without metadata");
        check(metas.size() == 1 && Radio::stream_title(metas[0]) == "A - B", "one title");
    }
    // No metadata: everything is audio.
    Radio::IcyState plain;
    std::string audio;
    std::vector<std::string> metas;
    Radio::deicy(plain, "xyz", 3, audio, metas);
    check(audio == "xyz" && metas.empty(), "no metaint");

    check(Radio::builtin().size() >= 4, "starter stations");
    for (const auto& s : Radio::builtin()) check(s.url.rfind("https://", 0) == 0, "starter stations use https");
    if (failed) return 1;
    std::printf("radio: unit checks passed\n");
    return 0;
}
