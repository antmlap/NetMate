#include "uci.hpp"

#include "eval.hpp"
#include "movegen.hpp"
#include "nnue.hpp"
#include "uci_output.hpp"

#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace ce {
namespace {

std::vector<std::string> split(const std::string& s) {
    std::istringstream iss(s);
    std::vector<std::string> out;
    std::string tok;
    while (iss >> tok) out.push_back(tok);
    return out;
}

}  // namespace

Uci::Uci() : tt_(64), search_(tt_) {
    search_.set_stop(&stop_);
    pos_.set_startpos();
    try_autoload_nnue();
}

void Uci::try_autoload_nnue() {
    if (!use_nnue_) {
        nnue::clear();
        return;
    }
    if (nnue::load(eval_file_)) return;
    // Fallbacks when cwd is not the repo root.
    if (nnue::load("./" + eval_file_)) return;
    nnue::clear();
}

Uci::~Uci() {
    stop_.store(true);
    join_search();
}

void Uci::join_search() {
    if (search_thread_.joinable()) search_thread_.join();
}

int Uci::loop() {
    std::string line;
    while (!quit_ && std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        handle_line(line);
    }
    // On EOF, wait for an in-flight search to finish (do not force-stop).
    // `quit` already sets stop_ before exiting the loop.
    join_search();
    return 0;
}

void Uci::handle_line(const std::string& line) {
    if (line.empty()) return;
    const auto tokens = split(line);
    if (tokens.empty()) return;

    const std::string& cmd = tokens[0];
    if (cmd == "uci") {
        cmd_uci();
    } else if (cmd == "isready") {
        cmd_isready();
    } else if (cmd == "ucinewgame") {
        cmd_ucinewgame();
    } else if (cmd == "position") {
        cmd_position(line.substr(cmd.size()));
    } else if (cmd == "go") {
        cmd_go(line.substr(cmd.size()));
    } else if (cmd == "stop") {
        cmd_stop();
    } else if (cmd == "quit") {
        cmd_quit();
    } else if (cmd == "eval" || cmd == "d") {
        cmd_eval();
    } else if (cmd == "setoption") {
        std::string name;
        std::string value;
        for (std::size_t i = 1; i < tokens.size(); ++i) {
            if (tokens[i] == "name") {
                name.clear();
                ++i;
                while (i < tokens.size() && tokens[i] != "value") {
                    if (!name.empty()) name.push_back(' ');
                    name += tokens[i++];
                }
                --i;
            } else if (tokens[i] == "value") {
                ++i;
                while (i < tokens.size()) {
                    if (!value.empty()) value.push_back(' ');
                    value += tokens[i++];
                }
                break;
            }
        }
        // Readiness is independent of search completion. Wait before replacing
        // resources the active worker could still be using.
        if (name == "Hash" || name == "UseNNUE" || name == "EvalFile") {
            stop_.store(true);
            join_search();
        }
        if (name == "Hash") {
            try {
                const int mb = std::stoi(value);
                if (mb >= 1 && mb <= 16384) tt_.resize(static_cast<std::size_t>(mb));
            } catch (...) {
            }
        } else if (name == "OwnBook") {
            own_book_ = (value == "true" || value == "1");
        } else if (name == "UseNNUE") {
            use_nnue_ = (value == "true" || value == "1");
            try_autoload_nnue();
        } else if (name == "EvalFile") {
            eval_file_ = value.empty() ? "nets/ce-chess768.bin" : value;
            try_autoload_nnue();
        }
    }
}

void Uci::cmd_uci() {
    write_uci_line("id name NetMate\n"
                   "id author Anthony Lapsley\n"
                   "option name Hash type spin default 64 min 1 max 16384\n"
                   "option name OwnBook type check default true\n"
                   "option name UseNNUE type check default true\n"
                   "option name EvalFile type string default nets/ce-chess768.bin\n"
                   "uciok");
}

void Uci::cmd_isready() {
    // Readiness is a ping. Waiting for the worker here would block the next stop.
    write_uci_line("readyok");
}

void Uci::cmd_ucinewgame() {
    stop_.store(true);
    join_search();
    // Age the TT instead of zeroing hundreds of MB / multi-GB on every game.
    tt_.new_search();
    stop_.store(false);
    pos_.set_startpos();
}

void Uci::cmd_position(const std::string& args) {
    join_search();
    auto tokens = split(args);
    if (tokens.empty()) return;

    std::size_t i = 0;
    if (tokens[i] == "startpos") {
        pos_.set_startpos();
        ++i;
    } else if (tokens[i] == "fen") {
        ++i;
        std::string fen;
        int fields = 0;
        while (i < tokens.size() && fields < 6) {
            if (!fen.empty()) fen.push_back(' ');
            fen += tokens[i++];
            ++fields;
        }
        pos_.set_fen(fen);
    }

    if (i < tokens.size() && tokens[i] == "moves") {
        ++i;
        for (; i < tokens.size(); ++i) {
            Move m = parse_uci_move(pos_, tokens[i]);
            if (m.is_null()) break;
            pos_.make_move(m);
        }
    }
}

void Uci::cmd_go(const std::string& args) {
    join_search();
    stop_.store(false);
    SearchLimits limits;
    limits.use_book = own_book_;
    auto tokens = split(args);

    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const std::string& t = tokens[i];
        auto next_i64 = [&]() -> std::int64_t {
            if (i + 1 >= tokens.size()) return 0;
            return std::stoll(tokens[++i]);
        };
        auto next_int = [&]() -> int {
            if (i + 1 >= tokens.size()) return 0;
            return std::stoi(tokens[++i]);
        };

        if (t == "depth") limits.depth = next_int();
        else if (t == "movetime") limits.movetime = next_i64();
        else if (t == "wtime") limits.wtime = next_i64();
        else if (t == "btime") limits.btime = next_i64();
        else if (t == "winc") limits.winc = next_i64();
        else if (t == "binc") limits.binc = next_i64();
        else if (t == "nodes") limits.nodes = next_i64();
        else if (t == "infinite") limits.infinite = true;
    }

    if (limits.depth == 0 && limits.movetime == 0 && limits.wtime == 0 && limits.btime == 0 &&
        !limits.infinite) {
        limits.movetime = 1000;
    }

    Position root = pos_;
    search_thread_ = std::thread([this, limits, root]() mutable {
        Move best = search_.think(root, limits);
        if (best.is_null()) {
            MoveList ml;
            generate_moves(root, ml);
            if (ml.size() > 0) best = ml[0];
        }
        write_uci_line("bestmove " + move_to_uci(best));
    });
}

void Uci::cmd_stop() {
    stop_.store(true);
}

void Uci::cmd_eval() {
    join_search();
    const int score = evaluate(pos_);
    const int stm = (pos_.side_to_move() == WHITE) ? score : -score;
    write_uci_line("info string eval cp " + std::to_string(score) + " stm cp " +
                   std::to_string(stm) + (nnue::is_loaded() ? " nnue" : " hce"));
}

void Uci::cmd_quit() {
    stop_.store(true);
    quit_ = true;
}

}  // namespace ce
