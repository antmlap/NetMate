#pragma once

#include "board.hpp"
#include "search.hpp"
#include "tt.hpp"

#include <atomic>
#include <string>
#include <thread>

namespace ce {

class Uci {
public:
    Uci();
    ~Uci();

    int loop();
    void handle_line(const std::string& line);

private:
    void cmd_uci();
    void cmd_isready();
    void cmd_ucinewgame();
    void cmd_position(const std::string& args);
    void cmd_go(const std::string& args);
    void cmd_stop();
    void cmd_quit();
    void cmd_eval();
    void join_search();
    void try_autoload_nnue();

    Position pos_;
    TranspositionTable tt_;
    Search search_;
    std::atomic<bool> stop_{false};
    std::thread search_thread_;
    bool quit_ = false;
    bool use_nnue_ = true;
    bool own_book_ = true;
    std::string eval_file_ = "nets/ce-chess768.bin";
};

}  // namespace ce
