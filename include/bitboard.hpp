#pragma once

#include "types.hpp"

#include <cstdint>

namespace ce {

using Bitboard = uint64_t;

constexpr Bitboard EMPTY_BB = 0ULL;
constexpr Bitboard FULL_BB = ~0ULL;

// ---------------------------------------------------------------------------
// File / rank masks
// ---------------------------------------------------------------------------
constexpr Bitboard FileABB = 0x0101010101010101ULL;
constexpr Bitboard FileBBB = FileABB << 1;
constexpr Bitboard FileCBB = FileABB << 2;
constexpr Bitboard FileDBB = FileABB << 3;
constexpr Bitboard FileEBB = FileABB << 4;
constexpr Bitboard FileFBB = FileABB << 5;
constexpr Bitboard FileGBB = FileABB << 6;
constexpr Bitboard FileHBB = FileABB << 7;

constexpr Bitboard Rank1BB = 0xFFULL;
constexpr Bitboard Rank2BB = Rank1BB << 8;
constexpr Bitboard Rank3BB = Rank1BB << 16;
constexpr Bitboard Rank4BB = Rank1BB << 24;
constexpr Bitboard Rank5BB = Rank1BB << 32;
constexpr Bitboard Rank6BB = Rank1BB << 40;
constexpr Bitboard Rank7BB = Rank1BB << 48;
constexpr Bitboard Rank8BB = Rank1BB << 56;

constexpr Bitboard file_bb(File f) { return FileABB << int(f); }
constexpr Bitboard rank_bb(Rank r) { return Rank1BB << (8 * int(r)); }
constexpr Bitboard file_bb(Square s) { return file_bb(file_of(s)); }
constexpr Bitboard rank_bb(Square s) { return rank_bb(rank_of(s)); }

// ---------------------------------------------------------------------------
// Square <-> bitboard
// ---------------------------------------------------------------------------
constexpr Bitboard square_bb(Square s) { return 1ULL << int(s); }

constexpr void set_bit(Bitboard& b, Square s) { b |= square_bb(s); }
constexpr void clear_bit(Bitboard& b, Square s) { b &= ~square_bb(s); }
constexpr bool test_bit(Bitboard b, Square s) { return (b & square_bb(s)) != 0; }

// ---------------------------------------------------------------------------
// Bitboard primitives
// ---------------------------------------------------------------------------
inline int popcount(Bitboard b) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_popcountll(b);
#else
    // SWAR fallback
    b = b - ((b >> 1) & 0x5555555555555555ULL);
    b = (b & 0x3333333333333333ULL) + ((b >> 2) & 0x3333333333333333ULL);
    b = (b + (b >> 4)) & 0x0F0F0F0F0F0F0F0FULL;
    return int((b * 0x0101010101010101ULL) >> 56);
#endif
}

inline Square lsb(Bitboard b) {
#if defined(__GNUC__) || defined(__clang__)
    return Square(__builtin_ctzll(b));
#else
    // De Bruijn
    constexpr uint64_t debruijn = 0x03F79D71B4CB0A89ULL;
    static constexpr int index64[64] = {
         0, 1,48, 2,57,49,28, 3,
        61,58,50,42,38,29,17, 4,
        62,55,59,36,53,51,43,22,
        45,39,33,30,24,18,12, 5,
        63,47,56,27,60,41,37,16,
        54,35,52,21,44,32,23,11,
        46,26,40,15,34,20,31,10,
        25,14,19, 9,13, 8, 7, 6
    };
    return Square(index64[((b & -b) * debruijn) >> 58]);
#endif
}

inline Square poplsb(Bitboard& b) {
    Square s = lsb(b);
    b &= b - 1;
    return s;
}

inline Square msb(Bitboard b) {
#if defined(__GNUC__) || defined(__clang__)
    return Square(63 ^ __builtin_clzll(b));
#else
    // Fall back: scan
    Square s = A1;
    while (b >>= 1) ++s;
    return s;
#endif
}

constexpr bool more_than_one(Bitboard b) { return b & (b - 1); }

// ---------------------------------------------------------------------------
// Safe shifts (mask off wrapping files)
// ---------------------------------------------------------------------------
constexpr Bitboard shift_n(Bitboard b) { return b << 8; }
constexpr Bitboard shift_s(Bitboard b) { return b >> 8; }
constexpr Bitboard shift_e(Bitboard b) { return (b & ~FileHBB) << 1; }
constexpr Bitboard shift_w(Bitboard b) { return (b & ~FileABB) >> 1; }
constexpr Bitboard shift_ne(Bitboard b) { return (b & ~FileHBB) << 9; }
constexpr Bitboard shift_nw(Bitboard b) { return (b & ~FileABB) << 7; }
constexpr Bitboard shift_se(Bitboard b) { return (b & ~FileHBB) >> 7; }
constexpr Bitboard shift_sw(Bitboard b) { return (b & ~FileABB) >> 9; }

template <Direction D>
constexpr Bitboard shift(Bitboard b) {
    if constexpr (D == NORTH) return shift_n(b);
    if constexpr (D == SOUTH) return shift_s(b);
    if constexpr (D == EAST) return shift_e(b);
    if constexpr (D == WEST) return shift_w(b);
    if constexpr (D == NORTH_EAST) return shift_ne(b);
    if constexpr (D == NORTH_WEST) return shift_nw(b);
    if constexpr (D == SOUTH_EAST) return shift_se(b);
    if constexpr (D == SOUTH_WEST) return shift_sw(b);
    return b;
}

constexpr Bitboard pawn_attacks_bb(Color c, Bitboard pawns) {
    return c == WHITE ? (shift_nw(pawns) | shift_ne(pawns))
                      : (shift_sw(pawns) | shift_se(pawns));
}

// Adjacent files for EP eligibility checks etc.
constexpr Bitboard adjacent_files_bb(Square s) {
    Bitboard f = file_bb(s);
    return shift_e(f) | shift_w(f);
}

// ---------------------------------------------------------------------------
// Between / ray tables (filled by init_bitboards)
// ---------------------------------------------------------------------------
inline Bitboard BetweenBB[SQUARE_NB][SQUARE_NB];
inline Bitboard RayBB[SQUARE_NB][SQUARE_NB];  // ray from a through b (or empty)
inline Bitboard LineBB[SQUARE_NB][SQUARE_NB]; // full rank/file/diag containing a,b

inline void init_bitboards() {
    static bool done = false;
    if (done) return;
    done = true;

    const Direction dirs[8] = {
        NORTH, SOUTH, EAST, WEST,
        NORTH_EAST, NORTH_WEST, SOUTH_EAST, SOUTH_WEST
    };

    for (int a = 0; a < SQUARE_NB; ++a) {
        for (int b = 0; b < SQUARE_NB; ++b) {
            BetweenBB[a][b] = 0;
            RayBB[a][b] = 0;
            LineBB[a][b] = 0;
        }
    }

    for (int ai = 0; ai < SQUARE_NB; ++ai) {
        Square a = Square(ai);
        for (Direction d : dirs) {
            Bitboard along = 0;
            Square s = a;
            for (;;) {
                File f = file_of(s);
                Rank r = rank_of(s);
                if (d == EAST || d == NORTH_EAST || d == SOUTH_EAST) {
                    if (f == FILE_H) break;
                }
                if (d == WEST || d == NORTH_WEST || d == SOUTH_WEST) {
                    if (f == FILE_A) break;
                }
                if (d == NORTH || d == NORTH_EAST || d == NORTH_WEST) {
                    if (r == RANK_8) break;
                }
                if (d == SOUTH || d == SOUTH_EAST || d == SOUTH_WEST) {
                    if (r == RANK_1) break;
                }
                s = s + d;
                if (!valid_sq(s)) break;
                set_bit(along, s);
                // Between: squares strictly between a and s
                BetweenBB[a][s] = along & ~square_bb(s);
                RayBB[a][s] = along;  // from a toward s inclusive of s
            }
            // Full line in both directions for any two squares on this ray
            Bitboard full = along | square_bb(a);
            // extend opposite
            Direction opp = Direction(-int(d));
            s = a;
            for (;;) {
                File f = file_of(s);
                Rank r = rank_of(s);
                if (opp == EAST || opp == NORTH_EAST || opp == SOUTH_EAST) {
                    if (f == FILE_H) break;
                }
                if (opp == WEST || opp == NORTH_WEST || opp == SOUTH_WEST) {
                    if (f == FILE_A) break;
                }
                if (opp == NORTH || opp == NORTH_EAST || opp == NORTH_WEST) {
                    if (r == RANK_8) break;
                }
                if (opp == SOUTH || opp == SOUTH_EAST || opp == SOUTH_WEST) {
                    if (r == RANK_1) break;
                }
                s = s + opp;
                if (!valid_sq(s)) break;
                set_bit(full, s);
            }
            Bitboard tmp = along;
            while (tmp) {
                Square b = poplsb(tmp);
                LineBB[a][b] = full;
                LineBB[b][a] = full;
            }
        }
    }
}

inline Bitboard between_bb(Square a, Square b) { return BetweenBB[a][b]; }
inline Bitboard line_bb(Square a, Square b) { return LineBB[a][b]; }

}  // namespace ce
