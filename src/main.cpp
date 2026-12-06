#include "nurikabe.hpp"

#include <charconv>
#include <iostream>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace nurikabe;

namespace {

template<class Integer>
Integer parse(std::string_view value) {
    Integer number{};
    const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size()) {
        throw std::invalid_argument("Expected an integer value");
    }
    return number;
}

Deadline finishBy(int milliseconds, bool allowExpired = false) {
    if (milliseconds < 0 || (milliseconds == 0 && !allowExpired)) {
        throw std::invalid_argument("Expected a positive time limit");
    }
    return Clock::now() + std::chrono::milliseconds(milliseconds);
}

Style parseStyle(std::string_view style) {
    if (style == "mixed") return Style::mixed;
    if (style == "balanced") return Style::balanced;
    if (style == "few-ones") return Style::fewOnes;
    if (style == "no-ones") return Style::noOnes;
    if (style == "no-small-clues") return Style::noSmallClues;
    if (style == "no-two-three") return Style::noTwoThree;
    if (style == "many-large") return Style::manyLarge;
    if (style == "many-threes") return Style::manyThrees;
    if (style == "many-small") return Style::manySmall;
    if (style == "wide-sea") return Style::wideSea;
    if (style == "extremes") return Style::extremes;
    if (style == "edge-clues") return Style::edgeClues;
    if (style == "open-center") return Style::openCenter;
    if (style == "corner-clues") return Style::cornerClues;
    throw std::invalid_argument("Unknown generation style; use --help for supported styles");
}

template<class Cell>
void printGrid(const std::vector<Cell>& grid) {
    if (grid.empty()) {
        std::cout << "null";
        return;
    }
    std::cout << '[';
    for (std::size_t cell = 0; cell < grid.size(); ++cell) {
        if (cell) std::cout << ',';
        std::cout << static_cast<int>(grid[cell]);
    }
    std::cout << ']';
}

int verify(int n, int milliseconds, int maxNodes) {
    const Board board(n);
    if (milliseconds < 0 || maxNodes < -1) throw std::invalid_argument("Invalid verification budget");
    std::vector<int> grid(board.area);
    std::string token;
    while (std::cin >> token) {
        grid.front() = parse<int>(token);
        for (int cell = 1; cell < board.area; ++cell) {
            if (!(std::cin >> token)) throw std::invalid_argument("Incomplete clue grid");
            grid[cell] = parse<int>(token);
        }
        const char* labels[] = {"none", "unique", "multiple", "timeout"};
        const auto proof = analyze(board, grid, finishBy(milliseconds, true), nullptr, nullptr, maxNodes);
        std::cout << "{\"status\":\"" << labels[static_cast<int>(proof.status)] << "\",\"solution\":";
        printGrid(proof.solution);
        std::cout << ",\"alternate\":";
        printGrid(proof.alternate);
        std::cout << "}\n";
    }
    if (!std::cin.eof()) throw std::invalid_argument("Expected integer clues");
    return 0;
}

int makeOne(int n, int milliseconds, std::uint32_t seed, Style style) {
    if (n < 5) throw std::invalid_argument("Expected a generation size between 5 and 30");
    const Board board(n);
    std::mt19937 random(seed);
    const auto grid = generate(board, random, finishBy(milliseconds), style);
    if (grid.empty()) return 1;
    printGrid(grid);
    std::cout << '\n';
    return 0;
}

int makePack(int n, int count, int milliseconds, std::uint32_t seed, Style style) {
    const Board board(n);
    if (n < 5 || count <= 0 || count > 10000) {
        throw std::invalid_argument("Expected size 5–30 and a count between 1 and 10000");
    }
    std::mt19937 random(seed);
    std::set<std::vector<int>> seen;
    for (int attempt = 0; attempt < count * 3 && static_cast<int>(seen.size()) < count; ++attempt) {
        const auto started = Clock::now();
        auto grid = generate(board, random, finishBy(milliseconds), style);
        if (grid.empty() || !seen.insert(grid).second) continue;
        printGrid(grid);
        std::cout << std::endl;
        const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started);
        std::cerr << n << 'x' << n << ": " << seen.size() << '/' << count << " (" << elapsed.count() << " ms)\n";
    }
    return static_cast<int>(seen.size()) == count ? 0 : 1;
}

}

int main(int argc, char* argv[]) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            std::cout << "Usage: nurikabe SIZE COUNT TIME_LIMIT_MS SEED [STYLE]\nStyles: mixed balanced few-ones no-ones no-small-clues no-two-three many-large many-threes many-small wide-sea extremes edge-clues open-center corner-clues\n";
            return 0;
        }
        if ((argc == 4 || argc == 5) && std::string_view(argv[1]) == "--verify") {
            return verify(parse<int>(argv[2]), parse<int>(argv[3]), argc == 5 ? parse<int>(argv[4]) : -1);
        }
        if (argc != 5 && argc != 6) throw std::invalid_argument("Usage: nurikabe SIZE COUNT TIME_LIMIT_MS SEED [STYLE]");
        const auto style = argc == 6 ? parseStyle(argv[5]) : Style::mixed;
        if (std::string_view(argv[1]) == "--once") {
            return makeOne(parse<int>(argv[2]), parse<int>(argv[3]), parse<std::uint32_t>(argv[4]), style);
        }
        return makePack(parse<int>(argv[1]), parse<int>(argv[2]), parse<int>(argv[3]), parse<std::uint32_t>(argv[4]), style);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 2;
    }
}
