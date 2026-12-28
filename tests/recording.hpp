#pragma once

#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>

// Input and checkpoint labels are shared by the headless and SDL3 tests.
template<class Advance, class Mark>
void recording(const std::string& path, Advance advance, Mark mark) {
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Unable to open input recording " + path);
    for (std::string line; std::getline(in, line);) {
        std::istringstream row(line.substr(0, line.find('#')));
        std::string key;
        if (!(row >> key)) continue;
        if (key == "@") {
            std::string label;
            if (!(row >> label)) throw std::runtime_error("Missing checkpoint label");
            mark(label, row);
            continue;
        }
        int hold = 0, count = 1, gap = 0;
        if (!(row >> hold)) throw std::runtime_error("Bad input duration");
        if (row >> std::ws && !row.eof()) {
            if (!(row >> count >> gap) || (row >> std::ws && !row.eof()))
                throw std::runtime_error("Expected a repeat count and release duration");
        }
        if (hold <= 0 || count <= 0 || gap < 0) throw std::runtime_error("Invalid timing");
        for (int i = 0; i < count; ++i) {
            advance(hold, key);
            if (gap) advance(gap, "wait");
        }
    }
}
