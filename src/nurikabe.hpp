#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <random>
#include <vector>

namespace nurikabe {

using Clock = std::chrono::steady_clock;
using Deadline = Clock::time_point;
using Colors = std::vector<std::int8_t>;

constexpr std::int8_t unknown = -1;
constexpr std::int8_t sea = 0;
constexpr std::int8_t land = 1;

struct Board {
    explicit Board(int size);
    int size, area;
    std::vector<std::vector<int>> neighbors, cellPools;
    std::vector<std::array<int, 4>> pools;
};

enum class Status { none, unique, multiple, timeout };
enum class Style { mixed, balanced, fewOnes, noOnes, noSmallClues, noTwoThree, manyLarge, manyThrees, manySmall, wideSea, extremes, edgeClues, openCenter, cornerClues };

struct Proof {
    Status status;
    Colors solution, alternate;
    int initialSea = 0;
};

Proof analyze(const Board& board, const std::vector<int>& grid, Deadline deadline,
              const Colors* preferred = nullptr, const Colors* fixed = nullptr, int maxNodes = -1);
std::vector<int> generate(const Board& board, std::mt19937& random, Deadline deadline, Style style = Style::mixed);

}
