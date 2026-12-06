#include "nurikabe.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace nurikabe {

Board::Board(int n) : size(n), area(0) {
    if (n < 1 || n > 30) throw std::invalid_argument("Board size must be between 1 and 30");
    area = n * n;
    neighbors.resize(area);
    cellPools.resize(area);
    for (int cell = 0; cell < area; ++cell) {
        const int row = cell / n;
        const int col = cell % n;
        auto& edge = neighbors[cell];
        if (row > 0) edge.push_back(cell - n);
        if (col > 0) edge.push_back(cell - 1);
        if (col + 1 < n) edge.push_back(cell + 1);
        if (row + 1 < n) edge.push_back(cell + n);
        if (col + 1 < n && row + 1 < n) {
            const int pool = static_cast<int>(pools.size());
            pools.push_back({cell, cell + 1, cell + n, cell + n + 1});
            for (const int member : pools.back()) cellPools[member].push_back(pool);
        }
    }
}

namespace {

constexpr int unowned = -1;
constexpr int sharedBorder = -2;

enum class Deduction { settled, contradiction, timeout };

struct Island {
    int clue;
    int size;
    std::vector<int> cells;
    std::vector<int> requiredPools;
};

class Solver {
public:
    Solver(const Board& board, Deadline deadline, const Colors* preferred, int maxNodes)
        : board(board), deadline(deadline), preferred(preferred), nodesRemaining(maxNodes),
          clueAt(board.area, unowned), owner(board.area), border(board.area),
          reachedBy(board.area), support(board.area), seen(board.area), distance(board.area),
          queue(board.area), visitOrder(board.area), shapeIndex(board.area) {}

    Proof run(const std::vector<int>& grid, const Colors* fixed) {
        if (static_cast<int>(grid.size()) != board.area) throw std::invalid_argument("Wrong clue grid size");
        Colors state(board.area, unknown);
        for (int cell = 0; cell < board.area; ++cell) {
            const int clue = grid[cell];
            if (clue < 0 || clue > board.area) throw std::invalid_argument("Clue exceeds board area");
            if (clue == 0) continue;
            state[cell] = land;
            clueAt[cell] = static_cast<int>(islands.size());
            islands.push_back({cell, clue, {}, {}});
            landTotal += clue;
        }
        if (landTotal > board.area) return {Status::none, {}, {}};
        seaTotal = board.area - landTotal;
        if (fixed) {
            if (static_cast<int>(fixed->size()) != board.area) throw std::invalid_argument("Wrong fixed grid size");
            for (int cell = 0; cell < board.area; ++cell) {
                const auto color = (*fixed)[cell];
                if (color == unknown) continue;
                if (color != sea && color != land) throw std::invalid_argument("Unrecognized fixed cell color");
                if (state[cell] == land && color == sea) return {Status::none, {}, {}};
                state[cell] = color;
            }
        }

        const auto status = search(state);
        if (status == Status::timeout || status == Status::multiple) {
            return {status, std::move(solution), std::move(alternate), openingSea};
        }
        return {solution.empty() ? Status::none : Status::unique, std::move(solution), {}, openingSea};
    }

private:
    const Board& board;
    Deadline deadline;
    const Colors* preferred;
    int nodesRemaining;
    std::vector<Island> islands;
    std::vector<int> clueAt, owner, border, reachedBy, support, seen, distance, queue, visitOrder, shapeIndex;
    std::vector<int> edge;
    int landTotal = 0, seaTotal = 0, visitNumber = 0, openingSea = 0;
    bool changed = false, firstPass = true;
    Colors solution, alternate;

    void force(Colors& state, int cell, std::int8_t color) {
        if (state[cell] != unknown) return;
        state[cell] = color;
        changed = true;
    }

    bool checkPools(Colors& state) {
        for (const auto& pool : board.pools) {
            int empty = 0;
            int last = -1;
            bool covered = false;
            for (const int cell : pool) {
                if (state[cell] == land) { covered = true; break; }
                if (state[cell] == unknown) { ++empty; last = cell; }
            }
            if (covered) continue;
            if (empty == 0) return false;
            if (empty == 1) force(state, last, land);
        }
        return true;
    }

    bool collectIslands(Colors& state) {
        std::fill(owner.begin(), owner.end(), unowned);
        std::fill(border.begin(), border.end(), unowned);
        std::fill(seen.begin(), seen.end(), 0);
        int stamp = 0;

        for (int start = 0; start < board.area; ++start) {
            if (state[start] != land || seen[start]) continue;
            ++stamp;
            int count = 1;
            int id = unowned;
            edge.clear();
            queue[0] = start;
            seen[start] = stamp;
            for (int head = 0; head < count; ++head) {
                const int cell = queue[head];
                if (clueAt[cell] >= 0) {
                    if (id >= 0) return false;
                    id = clueAt[cell];
                }
                for (const int next : board.neighbors[cell]) {
                    if (state[next] == sea || seen[next] == stamp) continue;
                    seen[next] = stamp;
                    if (state[next] == land) queue[count++] = next;
                    else edge.push_back(next);
                }
            }
            if (id < 0) {
                if (edge.empty()) return false;
                continue;
            }

            auto& island = islands[id];
            if (count > island.size) return false;
            island.cells.assign(queue.begin(), queue.begin() + count);
            for (const int cell : island.cells) owner[cell] = id;
            for (const int cell : edge) {
                border[cell] = border[cell] == unowned ? id : sharedBorder;
                if (count == island.size) force(state, cell, sea);
            }
        }
        for (int cell = 0; cell < board.area; ++cell) {
            if (border[cell] == sharedBorder) force(state, cell, sea);
        }
        return true;
    }

    // Count the reachable cells left on the clue's side if a cell is removed.
    std::pair<int, int> islandCut(Colors& state, int cell, int parent, int stamp, int available, int target) {
        const int index = visitOrder[cell] = ++visitNumber;
        int low = index;
        int subtree = 1;
        int separated = 0;
        for (const int next : board.neighbors[cell]) {
            if (next == parent || seen[next] != stamp) continue;
            if (visitOrder[next]) {
                low = std::min(low, visitOrder[next]);
            } else {
                const auto [below, count] = islandCut(state, next, cell, stamp, available, target);
                low = std::min(low, below);
                subtree += count;
                if (below >= index) separated += count;
            }
        }
        if (available - 1 - separated < target) force(state, cell, land);
        return {low, subtree};
    }

    bool checkIslandShapes(Colors& state, const Island& island, int stamp, int base, int count, int missing) {
        const int options = count - base;
        // Large shape domains fall back to complete cell search.
        if (options > 20 || missing > 5) return true;
        for (int i = base; i < count; ++i) shapeIndex[queue[i]] = i - base;

        using Mask = std::uint32_t;
        const auto option = [&](int cell) -> Mask {
            if (seen[cell] != stamp || distance[cell] == 0) return 0;
            return Mask{1} << shapeIndex[cell];
        };
        std::vector<Mask> required;
        for (const int index : island.requiredPools) {
            Mask choices = 0;
            bool covered = false;
            for (int cell : board.pools[index]) {
                if (state[cell] == land) { covered = true; break; }
                choices |= option(cell);
            }
            if (covered) continue;
            if (!choices) return false;
            required.push_back(choices);
        }

        Mask front = 0, occupied = 0, blocked = 0;
        std::array<Mask, 20> adjacent{};
        for (const int cell : island.cells) {
            for (const int next : board.neighbors[cell]) front |= option(next);
        }
        for (int i = 0; i < options; ++i) {
            const int cell = queue[base + i];
            if (state[cell] == land) occupied |= Mask{1} << i;
            for (const int next : board.neighbors[cell]) {
                const Mask bit = option(next);
                adjacent[i] |= bit;
                if (!bit && seen[next] != stamp && state[next] == land) blocked |= Mask{1} << i;
            }
        }

        std::unordered_set<Mask> visited;
        Mask allLand = (Mask{1} << options) - 1;
        Mask allSea = allLand, anyLand = 0;
        bool found = false;
        const auto expand = [&](const auto& self, Mask shape, Mask shore, int left) -> bool {
            if (visited.count(shape)) return true;
            if (visited.size() >= 800) return false;
            visited.insert(shape);
            const Mask frontier = shore & ~shape;
            if (left == 0) {
                if (frontier & occupied) return true;
                for (const auto mask : required) if (!(shape & mask)) return true;
                found = true;
                allLand &= shape;
                allSea &= frontier;
                anyLand |= shape;
                return true;
            }
            Mask choices = frontier & ~blocked;
            while (choices) {
                const int index = __builtin_ctz(choices);
                const Mask bit = Mask{1} << index;
                if (!self(self, shape | bit, shore | adjacent[index], left - 1)) return false;
                choices ^= bit;
            }
            return true;
        };
        if (!expand(expand, 0, front, missing)) return true;
        if (!found) return false;
        for (int i = 0; i < options; ++i) {
            const auto bit = Mask{1} << i;
            const int cell = queue[base + i];
            if (allLand & bit) force(state, cell, land);
            if (allSea & bit) force(state, cell, sea);
            if (!(anyLand & bit)) --support[cell];
        }
        return true;
    }

    bool checkReach(Colors& state, int id, bool cuts) {
        const auto& island = islands[id];
        const int base = static_cast<int>(island.cells.size());
        const int missing = island.size - base;
        if (!missing) return true;
        const int stamp = id + 1;
        int count = base;
        std::copy(island.cells.begin(), island.cells.end(), queue.begin());
        for (const int cell : island.cells) {
            seen[cell] = stamp;
            distance[cell] = 0;
        }
        for (int head = 0; head < count; ++head) {
            const int cell = queue[head];
            if (distance[cell] == missing) continue;
            for (const int next : board.neighbors[cell]) {
                if (seen[next] == stamp || state[next] == sea || border[next] == sharedBorder) continue;
                if ((border[next] >= 0 && border[next] != id) || (owner[next] >= 0 && owner[next] != id)) continue;
                seen[next] = stamp;
                distance[next] = distance[cell] + 1;
                queue[count++] = next;
                ++support[next];
                reachedBy[next] = id;
            }
        }
        if (count < island.size) return false;
        if (count == island.size) {
            for (int i = base; i < count; ++i) force(state, queue[i], land);
        } else if (cuts && !changed) {
            for (int i = 0; i < count; ++i) visitOrder[queue[i]] = 0;
            visitNumber = 0;
            islandCut(state, island.clue, -1, stamp, count, island.size);
            if (!changed && !checkIslandShapes(state, island, stamp, base, count, missing)) return false;
        }
        return true;
    }

    std::pair<int, bool> seaCut(Colors& state, int cell, int parent) {
        const int index = visitOrder[cell] = ++visitNumber;
        int low = index;
        bool containsSea = state[cell] == sea;
        for (const int next : board.neighbors[cell]) {
            if (next == parent || state[next] == land) continue;
            if (visitOrder[next]) {
                low = std::min(low, visitOrder[next]);
            } else {
                const auto [below, knownSea] = seaCut(state, next, cell);
                low = std::min(low, below);
                if (knownSea && below >= index) force(state, cell, sea);
                containsSea = containsSea || knownSea;
            }
        }
        return {low, containsSea};
    }

    bool checkSea(Colors& state, int start, int seaCount, bool cuts) {
        if (start < 0) return true;
        int reachedSea = 0;
        int count = 1;
        std::fill(visitOrder.begin(), visitOrder.end(), 0);
        visitOrder[start] = 1;
        queue[0] = start;
        for (int head = 0; head < count; ++head) {
            const int cell = queue[head];
            if (state[cell] == sea) ++reachedSea;
            for (const int next : board.neighbors[cell]) {
                if (state[next] == land || visitOrder[next]) continue;
                visitOrder[next] = 1;
                queue[count++] = next;
            }
        }
        if (reachedSea != seaCount || count < seaTotal) return false;
        for (int cell = 0; cell < board.area; ++cell) {
            if (!visitOrder[cell]) force(state, cell, land);
            else if (count == seaTotal) force(state, cell, sea);
        }
        if (cuts && !changed && seaCount < seaTotal) {
            std::fill(visitOrder.begin(), visitOrder.end(), 0);
            visitNumber = 0;
            seaCut(state, start, -1);
        }
        return true;
    }

    void findExclusivePools(const Colors& state) {
        for (auto& island : islands) island.requiredPools.clear();
        for (int index = 0; index < static_cast<int>(board.pools.size()); ++index) {
            int id = unowned;
            for (const int cell : board.pools[index]) {
                if (state[cell] == sea) continue;
                if (state[cell] == land || support[cell] != 1 || (id >= 0 && id != reachedBy[cell])) {
                    id = unowned;
                    break;
                }
                id = reachedBy[cell];
            }
            if (id >= 0) islands[id].requiredPools.push_back(index);
        }
    }

    Deduction propagate(Colors& state) {
        bool cuts = false;
        while (Clock::now() < deadline) {
            changed = false;
            if (!checkPools(state) || !collectIslands(state)) return Deduction::contradiction;
            std::fill(seen.begin(), seen.end(), 0);
            std::fill(support.begin(), support.end(), 0);
            for (int id = 0; id < static_cast<int>(islands.size()); ++id) {
                if (!checkReach(state, id, cuts)) return Deduction::contradiction;
            }
            int landCount = 0, seaCount = 0, firstSea = -1;
            for (int cell = 0; cell < board.area; ++cell) {
                if (support[cell] == 0 && owner[cell] < 0) {
                    if (state[cell] == land) return Deduction::contradiction;
                    force(state, cell, sea);
                }
                if (state[cell] == land) ++landCount;
                if (state[cell] == sea) { ++seaCount; firstSea = cell; }
            }
            if (landCount > landTotal || seaCount > seaTotal) return Deduction::contradiction;
            if (firstPass) {
                openingSea = seaCount;
                firstPass = false;
            }
            if (!checkSea(state, firstSea, seaCount, cuts)) return Deduction::contradiction;
            if (landCount == landTotal || seaCount == seaTotal) {
                const auto color = landCount == landTotal ? sea : land;
                for (int cell = 0; cell < board.area; ++cell) force(state, cell, color);
            }
            if (changed) {
                cuts = false;
            } else if (!cuts) {
                if (landCount + seaCount == board.area) return Deduction::settled;
                findExclusivePools(state);
                cuts = true;
            } else {
                return Deduction::settled;
            }
        }
        return Deduction::timeout;
    }

    int chooseCell(const Colors& state) const {
        int best = -1;
        int bestScore = std::numeric_limits<int>::min();
        for (int cell = 0; cell < board.area; ++cell) {
            if (state[cell] != unknown) continue;
            int score = (border[cell] >= 0 ? 3 : 0) - support[cell] + 1;
            for (const int next : board.neighbors[cell]) if (state[next] != unknown) score += 2;
            if (score <= bestScore) continue;
            bestScore = score;
            best = cell;
        }
        return best;
    }

    Status search(Colors& state) {
        if (nodesRemaining == 0) return Status::timeout;
        if (nodesRemaining > 0) --nodesRemaining;
        const auto result = propagate(state);
        if (result == Deduction::timeout || Clock::now() >= deadline) return Status::timeout;
        if (result == Deduction::contradiction) return Status::none;
        const int cell = chooseCell(state);
        if (cell < 0) {
            if (solution.empty()) {
                solution = state;
                return Status::unique;
            }
            alternate = state;
            return Status::multiple;
        }

        const auto first = preferred && (*preferred)[cell] == land ? land : sea;
        Colors branch = state;
        branch[cell] = first;
        const auto outcome = search(branch);
        if (outcome == Status::timeout || outcome == Status::multiple) return outcome;
        state[cell] = 1 - first;
        return search(state);
    }
};

}

Proof analyze(const Board& board, const std::vector<int>& grid, Deadline deadline,
              const Colors* preferred, const Colors* fixed, int maxNodes) {
    if (preferred && static_cast<int>(preferred->size()) != board.area) {
        throw std::invalid_argument("Wrong preferred grid size");
    }
    if (maxNodes < -1) throw std::invalid_argument("Expected a nonnegative node limit or -1");
    return Solver(board, deadline, preferred, maxNodes).run(grid, fixed);
}

}
