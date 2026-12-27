#pragma once

#include <iostream>
#include <mutex>
#include <string>

namespace ce {

// The search thread can emit progress while the input thread answers isready.
inline void write_uci_line(const std::string& line) {
    static std::mutex output_mutex;
    const std::lock_guard<std::mutex> lock(output_mutex);
    std::cout << line << std::endl;
}

}  // namespace ce
