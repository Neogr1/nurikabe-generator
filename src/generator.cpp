#include "nurikabe.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <set>
#include <string>
#include <unordered_set>
#include <utility>

// Original stochastic layouts followed by counterexample-guided clue placement.
// Every returned grid has an unrestricted uniqueness proof; local windows only
// discover alternative colorings that guide the next clue arrangement.
namespace nurikabe {
namespace {
using Islands = std::vector<std::vector<int>>;
struct Move { int island, cell; };
struct Exchange { int from, to; };
struct Local { std::vector<int> forced; std::vector<Exchange> conflicts; };
struct Random {
  std::mt19937& engine;
  double unit() { return double(engine()) / 4294967296.0; }
  int index(int size) { return int(unit() * size); }
};
bool expired(Deadline deadline) { return Clock::now() >= deadline; }
Deadline limited(Deadline deadline, double milliseconds) {
  return std::min(deadline, Clock::now() + std::chrono::milliseconds(int(milliseconds)));
}

bool balanced(int n, const Islands& islands, Style style) {
  const double count = islands.size();
  int land = 0, singletons = 0;
  std::array<int, 10> sizes{};
  for (const auto& island : islands) {
    land += island.size();
    if (island.size() > 9) return false;
    sizes[island.size()]++;
    if (island.size() == 1) singletons++;
  }
  const double area = n * n;
  switch (style) {
    case Style::noSmallClues: return sizes[1] + sizes[2] == 0;
    case Style::noTwoThree: return sizes[2] + sizes[3] == 0;
    case Style::manyLarge: return sizes[5]+sizes[6]+sizes[7]+sizes[8]+sizes[9] >= count * .40;
    case Style::manyThrees: return sizes[3] >= count * .55;
    case Style::manySmall: return sizes[1]+sizes[2] >= count * .55 && sizes[1] <= count * .25;
    case Style::wideSea: return land <= area * .36 && sizes[1] <= count * .25;
    case Style::extremes: return sizes[1] >= count*.10 && sizes[7]+sizes[8]+sizes[9] >= count*.15 && sizes[3]+sizes[4]+sizes[5]+sizes[6] <= count*.35;
    case Style::edgeClues: return true; // Checked after choosing clue positions.
    default: break;
  }
  if (style == Style::fewOnes || style == Style::noOnes) {
    const double singletonLimit = style == Style::noOnes ? 0 : .10;
    return count >= std::max(3., n * n * .10) && count <= n * n * .18
      && land >= n * n * .38 && land <= n * n * .48
      && singletons <= count * singletonLimit;
  }
  if (n < 15) return count >= 3 && singletons <= std::ceil(count * .45);
  if (n < 20) return singletons <= count * .43;
  const double scale = double(n * n) / 400;
  int large = 0;
  for (int size = 5; size <= 9; size++) large += sizes[size];
  return count >= (n > 20 ? 68 : 64) * scale && count <= (n > 20 ? 76 : 78) * scale
    && land >= (n > 20 ? 160 : 156) * scale && land <= (n > 20 ? 172 : 173) * scale
    && singletons <= count * .41
    && sizes[2] >= count * .17 && sizes[2] <= count * .39
    && sizes[3] >= count * .15 && sizes[3] <= count * .35
    && sizes[4] >= count * .05 && sizes[4] <= count * .20
    && large >= 2 * scale && large <= count * .12
    && sizes[6] + sizes[7] + sizes[8] + sizes[9] > 0;
}

Islands createLayout(const Board& board, Random& random, Deadline deadline, Style style) {
  struct Anchor { int n; double clues, land; std::array<double, 9> shares; };
  static const Anchor anchors[] = {
    {5, 4.3, .37, {.30,.25,.20,.14,.07,.03,.01,0,0}},
    {7, 6.8, .40, {.27,.20,.16,.11,.12,.08,.04,.02,0}},
    {10, 13, .40, {.27,.23,.17,.11,.10,.06,.04,.02,0}},
    {15, 35, .40, {.33,.25,.19,.10,.06,.04,.02,.01,0}},
    {20, 71, .411, {.33,.28,.23,.11,.025,.015,.008,.002,0}},
    {25, 111, .411, {.33,.28,.23,.11,.025,.015,.008,.002,0}},
    {30, 160, .411, {.33,.28,.23,.11,.025,.015,.008,.002,0}},
  };
  int upper = 0;
  while (anchors[upper].n < board.size) upper++;
  const auto& a = anchors[std::max(0, upper - 1)];
  const auto& b = anchors[upper];
  const double t = a.n == b.n ? 0 : double(board.size - a.n) / (b.n - a.n);
  auto mix = [t](double x, double y) { return x + (y - x) * t; };
  const bool scarce = style == Style::fewOnes || style == Style::noOnes;
  double targetClues = (scarce ? board.area * .14 : mix(a.clues, b.clues)) + (random.unit() - .5) * std::max(2., board.size * .4);
  double targetLand = board.area * ((scarce ? .43 : mix(a.land, b.land)) + (random.unit() - .5) * (board.size <= 7 ? .10 : .025));
  std::array<double, 10> targets{};
  double weightSum = 0;
  const std::array<double, 9> scarceShares = {style == Style::noOnes ? 0. : .025, .40, .30, .15, .07, .035, .015, .005, 0.};
  std::array<double, 9> shares = scarceShares;
  bool concept = true;
  double density = .43, clueDensity = .14;
  switch (style) {
    case Style::noSmallClues: shares={0,0,.90,.08,.02,0,0,0,0}; clueDensity=.15; density=.47; break;
    case Style::noTwoThree: shares={.48,0,0,.42,.08,.02,0,0,0}; clueDensity=.17; density=.45; break;
    case Style::manyLarge: shares={.45,.10,0,0,.38,.05,.02,0,0}; clueDensity=.15; density=.46; break;
    case Style::manyThrees: shares={.04,.15,.70,.07,.02,.01,.01,0,0}; break;
    case Style::manySmall: shares={.16,.57,.15,.07,.03,.01,.01,0,0}; clueDensity=.18; break;
    case Style::wideSea: shares={.16,.60,.18,.04,.01,.01,0,0,0}; clueDensity=.15; density=.345; break;
    case Style::extremes: shares={.24,.56,0,0,0,0,.17,.02,.01}; clueDensity=.16; density=.45; break;
    case Style::edgeClues: shares={.30,.30,.22,.10,.04,.02,.01,.01,0}; clueDensity=.17; density=.40; break;
    default: concept=false; break;
  }
  if (board.size < 15) {
    switch (style) {
      case Style::noSmallClues: shares={0,0,.60,.22,.10,.05,.02,.01,0}; clueDensity=.12; density=.43; break;
      case Style::noTwoThree: shares={.18,0,0,.45,.20,.10,.04,.02,.01}; clueDensity=.12; density=.43; break;
      case Style::manyLarge: shares={.12,.20,.08,.10,.25,.13,.07,.04,.01}; clueDensity=.105; density=.43; break;
      case Style::extremes: shares={.24,.48,.01,.01,.01,.01,.12,.08,.04}; clueDensity=.13; density=.43; break;
      default: break;
    }
  }
  if (concept) { targetClues=board.area*clueDensity; targetLand=board.area*density; }
  for (int size = 1; size <= 9; size++) {
    targets[size] = (concept ? shares[size-1] : scarce ? scarceShares[size - 1] : mix(a.shares[size - 1], b.shares[size - 1])) * (.65 + random.unit() * .7);
    weightSum += targets[size];
  }
  for (int size = 1; size <= 9; size++) targets[size] *= targetClues / weightSum;
  const int maxSize = board.size < 7 ? 7 : 9;
  Colors land(board.area, 0);
  std::vector<int> visited(board.area, 0), queue(board.area);
  int stamp = 0;
  struct Inspection { double score; int poolCount, excess; };
  auto inspect = [&](Islands* keep) {
    std::array<int, 10> sizes{};
    int landCount = 0, islandCount = 0, excess = 0, edgeIslands = 0;
    stamp++;
    if (keep) keep->clear();
    for (int p = 0; p < board.area; p++) {
      if (!land[p] || visited[p] == stamp) continue;
      int head = 0, tail = 1;
      queue[0] = p;
      visited[p] = stamp;
      while (head < tail) {
        for (int next : board.neighbors[queue[head++]]) {
          if (land[next] && visited[next] != stamp) {
            visited[next] = stamp;
            queue[tail++] = next;
          }
        }
      }
      bool edge = false;
      for (int i=0;i<tail;i++) { int cell=queue[i]; if (cell/board.size==0 || cell/board.size==board.size-1 || cell%board.size==0 || cell%board.size==board.size-1) edge=true; }
      edgeIslands += edge;
      landCount += tail;
      islandCount++;
      if (tail > maxSize) excess += (tail - maxSize) * (tail - maxSize);
      sizes[std::min(tail, 9)]++;
      if (keep) keep->emplace_back(queue.begin(), queue.begin() + tail);
    }
    double score = excess * 12 + std::pow(landCount - targetLand, 2) * .05
      + std::pow(islandCount - targetClues, 2) * .15;
    for (int size = 1; size <= 9; size++) score += std::pow(sizes[size] - targets[size], 2) / (targets[size] + 1) * 1.4;
    if (concept) {
      for (int size=1;size<=9;size++) if (shares[size-1]==0) score += sizes[size]*30;
      if (style==Style::edgeClues) score += std::pow(std::max(0., islandCount*.40-edgeIslands),2)*6;
    }
    int pools = 0;
    for (const auto& square : board.pools) {
      if (!(land[square[0]] || land[square[1]] || land[square[2]] || land[square[3]])) pools++;
    }
    return Inspection{score + pools * 9, pools, excess};
  };
  auto seaConnected = [&]() {
    int first = -1, count = 0;
    for (int p = 0; p < board.area; p++) if (!land[p]) { count++; first = p; }
    if (first < 0) return false;
    stamp++;
    int head = 0, tail = 1;
    queue[0] = first;
    visited[first] = stamp;
    while (head < tail) {
      for (int next : board.neighbors[queue[head++]]) {
        if (!land[next] && visited[next] != stamp) {
          visited[next] = stamp;
          queue[tail++] = next;
        }
      }
    }
    return tail == count;
  };
  auto current = inspect(nullptr);
  Islands best;
  double bestScore = std::numeric_limits<double>::infinity();
  const int iterations = board.area * 80;
  for (int step = 0; step < iterations; step++) {
    if ((step & 127) == 0 && expired(deadline)) break;
    int p = random.index(board.area);
    if (current.poolCount && random.unit() < .55) {
      const int start = random.index(board.pools.size());
      for (int j = 0; j < int(board.pools.size()); j++) {
        const auto& square = board.pools[(start + j) % board.pools.size()];
        if (!(land[square[0]] || land[square[1]] || land[square[2]] || land[square[3]])) {
          p = square[random.index(4)];
          break;
        }
      }
    }
    const int wasLand = land[p];
    land[p] = 1 - wasLand;
    const auto next = inspect(nullptr);
    const double progress = double(step) / iterations;
    const double temperature = std::max(.08, 1.8 * (1 - progress) * (1 - progress));
    const bool accept = next.score < current.score || random.unit() < std::exp((current.score - next.score) / temperature);
    bool removable = false;
    if (wasLand) for (int cell : board.neighbors[p]) if (!land[cell]) { removable = true; break; }
    if (accept && (wasLand ? removable : seaConnected())) {
      current = next;
      if (!current.poolCount && !current.excess && current.score < bestScore) {
        bestScore = current.score;
        inspect(&best);
        if (bestScore < .8) break;
      }
    } else land[p] = wasLand;
  }
  return best;
}

Local localAlternatives(const Board& board, const Islands& islands) {
  std::vector<int> owner(board.area, -1), visited(board.area, 0), queue(board.area);
  int seaSize = board.area, stamp = 0;
  for (int id = 0; id < int(islands.size()); id++) {
    seaSize -= islands[id].size();
    for (int cell : islands[id]) owner[cell] = id;
  }
  auto reachable = [&](int start, int id) {
    stamp++;
    int length = 1;
    queue[0] = start;
    visited[start] = stamp;
    for (int head = 0; head < length; head++) {
      for (int next : board.neighbors[queue[head]]) {
        if (owner[next] == id && visited[next] != stamp) {
          visited[next] = stamp;
          queue[length++] = next;
        }
      }
    }
    return length;
  };
  Local local{std::vector<int>(islands.size(), -1), {}};
  for (int id = 0; id < int(islands.size()); id++) {
    const auto& island = islands[id];
    if (island.size() < 2) continue;
    for (int from : island) {
      const int start = island[0] == from ? island[1] : island[0];
      std::vector<int> perimeter;
      for (int cell : island) if (cell != from) {
        for (int next : board.neighbors[cell]) if (owner[next] < 0) perimeter.push_back(next);
      }
      std::sort(perimeter.begin(), perimeter.end());
      perimeter.erase(std::unique(perimeter.begin(), perimeter.end()), perimeter.end());
      owner[from] = -1;
      if (reachable(start, id) == int(island.size()) - 1) {
        for (int to : perimeter) {
          bool touching = false;
          for (int cell : board.neighbors[to]) if (owner[cell] >= 0 && owner[cell] != id) { touching = true; break; }
          if (touching) continue;
          owner[to] = id;
          bool createsPool = false;
          for (int p : board.cellPools[from]) {
            bool allSea = true;
            for (int cell : board.pools[p]) if (owner[cell] >= 0) { allSea = false; break; }
            if (allSea) { createsPool = true; break; }
          }
          const bool valid = !createsPool && reachable(from, -1) == seaSize;
          owner[to] = -1;
          if (!valid) continue;
          if (local.forced[id] < 0) local.forced[id] = from;
          else local.conflicts.push_back({from, to});
          break;
        }
      }
      owner[from] = id;
    }
  }
  return local;
}

Islands editLayout(const Board& board, const Islands& islands, int focus, Random& random, const Exchange* exchange = nullptr) {
  Colors colors(board.area, 0);
  int landCount = 0;
  for (const auto& island : islands) {
    landCount += island.size();
    for (int cell : island) colors[cell] = 1;
  }
  const int row = focus / board.size, col = focus % board.size;
  std::vector<int> land, sea;
  for (int y = std::max(0, row - 2); y <= std::min(board.size - 1, row + 2); y++) {
    for (int x = std::max(0, col - 2); x <= std::min(board.size - 1, col + 2); x++) {
      if (std::abs(y - row) + std::abs(x - col) > 3) continue;
      const int cell = y * board.size + x;
      (colors[cell] ? land : sea).push_back(cell);
    }
  }
  if (land.empty() || sea.empty()) return {};
  const int from = exchange ? exchange->from : land[random.index(land.size())];
  const int to = exchange ? exchange->to : sea[random.index(sea.size())];
  colors[from] = 0;
  colors[to] = 1;
  for (int p : board.cellPools[from]) {
    bool allSea = true;
    for (int cell : board.pools[p]) if (colors[cell]) { allSea = false; break; }
    if (allSea) return {};
  }
  std::vector<bool> visited(board.area, false);
  auto component = [&](int start) {
    std::vector<int> cells{start};
    visited[start] = true;
    for (size_t head = 0; head < cells.size(); head++) {
      for (int next : board.neighbors[cells[head]]) {
        if (!visited[next] && colors[next] == colors[start]) {
          visited[next] = true;
          cells.push_back(next);
        }
      }
    }
    return cells;
  };
  if (int(component(from).size()) != board.area - landCount) return {};
  Islands revised;
  for (int cell = 0; cell < board.area; cell++) {
    if (!colors[cell] || visited[cell]) continue;
    auto island = component(cell);
    if (island.size() > 9) return {};
    revised.push_back(std::move(island));
  }
  return revised;
}

bool variedSpacing(const Board& board, const std::vector<int>& positions) {
  if (board.size < 15) return true;
  std::vector<bool> marked(board.area, false);
  for (int cell : positions) marked[cell] = true;
  int nearby = 0;
  for (int cell : positions) {
    const int y = cell / board.size, x = cell % board.size;
    bool found = false;
    for (int dy = -2; dy <= 2 && !found; dy++) {
      for (int dx = -2 + std::abs(dy); dx <= 2 - std::abs(dy); dx++) {
        if (dy == 0 && dx == 0) continue;
        const int ny = y + dy, nx = x + dx;
        if (ny >= 0 && ny < board.size && nx >= 0 && nx < board.size && marked[ny * board.size + nx]) { found = true; break; }
      }
    }
    if (found) nearby++;
  }
  return nearby >= positions.size() * .64 && nearby <= positions.size() * .91;
}

std::vector<Move> alternativeMoves(const Board& board, const Islands& islands, const std::vector<int>& forced, const Colors& alternate) {
  std::vector<int> sizes(board.area, 0);
  for (int start = 0; start < board.area; start++) {
    if (!alternate[start] || sizes[start]) continue;
    std::vector<int> cells{start};
    sizes[start] = 1;
    for (size_t head = 0; head < cells.size(); head++) {
      for (int next : board.neighbors[cells[head]]) {
        if (alternate[next] == 1 && !sizes[next]) { sizes[next] = 1; cells.push_back(next); }
      }
    }
    for (int cell : cells) sizes[cell] = cells.size();
  }
  std::vector<Move> moves;
  for (int id = 0; id < int(islands.size()); id++) if (forced[id] < 0) {
    for (int cell : islands[id]) if (sizes[cell] != int(islands[id].size())) moves.push_back({id, cell});
  }
  return moves;
}

bool placeClues(std::vector<int>& positions, const std::vector<std::vector<Move>>& alternatives, Random& random, Deadline deadline) {
  if (alternatives.empty()) return true;
  std::vector<bool> locked(positions.size(), false);
  int budget = 256;
  auto search = [&](auto&& self) -> bool {
    if (--budget < 0 || expired(deadline)) return false;
    const std::vector<Move>* choices = nullptr;
    std::vector<Move> available, best;
    for (const auto& moves : alternatives) {
      bool satisfied = false;
      for (const auto& move : moves) if (positions[move.island] == move.cell) { satisfied = true; break; }
      if (satisfied) continue;
      available.clear();
      for (const auto& move : moves) if (!locked[move.island]) available.push_back(move);
      if (available.empty()) return false;
      if (!choices || available.size() < best.size()) { best = available; choices = &best; }
    }
    if (!choices) return true;
    // Own the options: recursive calls build their own local vectors.
    const auto options = best;
    const int start = random.index(options.size());
    for (int step = 0; step < int(options.size()); step++) {
      const auto move = options[(start + step) % options.size()];
      const int previous = positions[move.island];
      locked[move.island] = true;
      positions[move.island] = move.cell;
      if (self(self)) return true;
      positions[move.island] = previous;
      locked[move.island] = false;
    }
    return false;
  };
  return search(search);
}

struct ClueResult { std::vector<int> grid; int focus = -1; };
ClueResult tryClues(const Board& board, const Islands& islands, const std::vector<int>& forced, Random& random, Deadline deadline, Style style) {
  Colors intended(board.area, 0);
  for (const auto& island : islands) for (int cell : island) intended[cell] = 1;
  auto randomPositions = [&]() {
    std::vector<int> positions(islands.size());
    for (int id = 0; id < int(islands.size()); id++) positions[id] = forced[id] < 0 ? islands[id][random.index(islands[id].size())] : forced[id];
    if (style==Style::edgeClues) {
      for (int id=0;id<int(islands.size());id++) if (forced[id]<0) {
        std::vector<int> edges;
        for (int cell:islands[id]) if (cell/board.size==0 || cell/board.size==board.size-1 || cell%board.size==0 || cell%board.size==board.size-1) edges.push_back(cell);
        if (!edges.empty()) positions[id]=edges[random.index(edges.size())];
      }
    }
    return positions;
  };
  auto positions = randomPositions();
  std::unordered_set<std::string> visited;
  std::vector<std::vector<Move>> alternatives;
  int focus = -1, consecutiveTimeouts = 0, windowCursor = 0;
  const int trials = board.size > 20 ? 104 : board.size >= 15 ? 46 : 28;
  for (int trial = 0; trial < trials && !expired(deadline); trial++) {
    if (!placeClues(positions, alternatives, random, deadline)) break;
    std::string key;
    for (int cell : positions) { key += std::to_string(cell); key += ','; }
    int edgeCount=0;
    for (int cell:positions) if(cell/board.size==0 || cell/board.size==board.size-1 || cell%board.size==0 || cell%board.size==board.size-1) edgeCount++;
    if (!visited.insert(key).second || (style==Style::edgeClues ? edgeCount < positions.size()*.35 : (style <= Style::noOnes && !variedSpacing(board, positions)))) { positions = randomPositions(); continue; }
    std::vector<int> grid(board.area, 0);
    for (int id = 0; id < int(islands.size()); id++) grid[positions[id]] = islands[id].size();
    Proof proof;
    bool hasCounterexample = false;
    if (board.size > 20) {
      const int width = 8;
      const int steps = int(std::ceil((board.size - width) / 6.0)) + 1;
      for (int scan = 0; scan < 4 && !expired(deadline); scan++) {
        const int index = windowCursor++ % (steps * steps);
        const int top = std::min(board.size - width, index / steps * 6);
        const int left = std::min(board.size - width, index % steps * 6);
        Colors fixed = intended;
        for (int row = top; row < top + width; row++) std::fill(fixed.begin() + row * board.size + left, fixed.begin() + row * board.size + left + width, -1);
        auto local = analyze(board, grid, limited(deadline, 20), &intended, &fixed);
        if (local.status == Status::multiple) { proof = std::move(local); hasCounterexample = true; break; }
      }
    }
    // A restricted solve is never accepted as a uniqueness certificate.
    if (!hasCounterexample) proof = analyze(board, grid, limited(deadline, board.size > 20 ? 65 * std::pow(board.size / 20.0, 3) : 65), &intended);
    if (proof.status == Status::unique && proof.solution == intended
      && (style > Style::noOnes || board.size < 15 || proof.initialSea <= board.area * (board.size >= 20 ? .36 : .43))) return {grid, focus};
    if (proof.status == Status::multiple) {
      consecutiveTimeouts = 0;
      std::vector<int> changes;
      for (const auto& island : islands) for (int cell : island) if (proof.alternate[cell] == 0) changes.push_back(cell);
      if (!changes.empty()) focus = changes[random.index(changes.size())];
      auto moves = alternativeMoves(board, islands, forced, proof.alternate);
      if (moves.empty()) break;
      alternatives.push_back(std::move(moves));
    } else {
      if (proof.status == Status::timeout && ++consecutiveTimeouts >= 5) break;
      positions = randomPositions();
    }
  }
  return {{}, focus};
}

// Certified irregular starts make rare constraints practical within a short budget.
// Every returned board has six fresh clue moves into cells that were sea, and
// every accepted move receives a complete unrestricted uniqueness proof.
std::vector<int> walkClues(const Board& board, Random& random, Deadline deadline, Style style) {
  if (board.size != 20) return {};
  if (style != Style::noSmallClues && style != Style::openCenter && style != Style::extremes) return {};
  std::vector<int> grid(board.area, 0), positions;
  if (style == Style::openCenter) {
    const std::vector<std::pair<int,int>> clues = {
      {10,3}, {26,2}, {32,2}, {34,2}, {40,2}, {49,3}, {58,3}, {64,1},
      {74,1}, {77,5}, {81,6}, {86,2}, {92,3}, {108,2}, {110,2}, {115,1},
      {119,1}, {121,4}, {125,4}, {143,2}, {148,2}, {150,2}, {152,1}, {155,3},
      {158,2}, {181,2}, {186,1}, {192,3}, {195,3}, {203,3}, {205,1}, {207,3},
      {217,3}, {221,2}, {235,4}, {243,2}, {245,2}, {248,2}, {251,2}, {254,1},
      {259,1}, {282,2}, {287,1}, {290,3}, {292,1}, {297,2}, {304,3}, {315,4},
      {322,2}, {326,2}, {328,3}, {332,2}, {338,2}, {340,2}, {347,3}, {362,1},
      {371,2}, {374,3}, {377,2}, {381,1}, {384,3}
    };
    std::fill(grid.begin(), grid.end(), 0); positions.clear();
    for (auto [cell, value] : clues) { grid[cell] = value; positions.push_back(cell); }
  }
  if (style == Style::extremes) {
    const std::vector<std::pair<int,int>> clues = {
      {3,1}, {6,2}, {8,7}, {22,2}, {32,7}, {51,2}, {54,1}, {56,1},
      {58,2}, {73,1}, {75,2}, {77,1}, {79,1}, {84,8}, {87,2}, {90,3},
      {101,2}, {113,1}, {116,2}, {118,1}, {122,2}, {126,2}, {128,1}, {134,2},
      {139,1}, {140,1}, {149,1}, {152,3}, {157,1}, {161,1}, {163,1}, {165,2},
      {175,1}, {186,9}, {191,7}, {197,1}, {199,2}, {201,2}, {203,2}, {210,1},
      {215,2}, {225,1}, {234,1}, {241,2}, {246,7}, {255,7}, {264,2}, {271,2},
      {274,5}, {279,2}, {283,1}, {288,7}, {295,2}, {301,2}, {322,2}, {324,1},
      {340,1}, {345,7}, {350,2}, {361,1}, {369,2}, {391,6}, {397,7}, {399,2}
    };
    std::fill(grid.begin(), grid.end(), 0); positions.clear();
    for (auto [cell, value] : clues) { grid[cell] = value; positions.push_back(cell); }
  }
  if (style == Style::noSmallClues) {
    const std::vector<std::pair<int,int>> clues = {
      {2,3}, {4,3}, {8,4}, {14,4}, {18,3}, {27,5}, {33,3}, {43,4},
      {55,3}, {61,3}, {77,3}, {86,3}, {90,3}, {92,3}, {101,3}, {105,3},
      {114,3}, {123,3}, {129,3}, {137,3}, {160,3}, {162,3}, {164,3}, {170,3},
      {176,3}, {188,3}, {198,3}, {211,3}, {215,3}, {224,3}, {232,3}, {246,3},
      {256,3}, {262,3}, {268,3}, {272,4}, {278,3}, {283,3}, {291,3}, {301,3},
      {314,4}, {324,3}, {328,3}, {342,3}, {350,3}, {352,3}, {358,3}, {375,3},
      {385,3}, {387,4}
    };
    std::fill(grid.begin(), grid.end(), 0); positions.clear();
    for (auto [cell, value] : clues) { grid[cell] = value; positions.push_back(cell); }
  }
  auto proof = analyze(board, grid, limited(deadline, 100));
  if (proof.status != Status::unique) return {};
  Colors solution = proof.solution;
  auto shapeScore = [&](const Colors& colors) {
    std::vector<bool> seen(board.area, false);
    int bent = 0;
    for (int start = 0; start < board.area; start++) if (colors[start] && !seen[start]) {
      std::vector<int> cells{start}; seen[start] = true;
      bool sameRow = true, sameColumn = true;
      for (size_t head = 0; head < cells.size(); head++) {
        const int cell = cells[head];
        sameRow &= cell / board.size == start / board.size;
        sameColumn &= cell % board.size == start % board.size;
        for (int next : board.neighbors[cell]) if (colors[next] && !seen[next]) {
          seen[next] = true; cells.push_back(next);
        }
      }
      bent += !sameRow && !sameColumn;
    }
    return bent;
  };
  const int minimumScore = style == Style::noSmallClues ? int(std::ceil(positions.size() * .50)) : shapeScore(solution);
  int score = shapeScore(solution), accepted = 0;
  for (int trial = 0; trial < 100000 && !expired(deadline); trial++) {
    const int id = random.index(positions.size()), from = positions[id];
    const int y = from / board.size + random.index(7) - 3;
    const int x = from % board.size + random.index(7) - 3;
    if (y < 0 || y >= board.size || x < 0 || x >= board.size) continue;
    const int to = y * board.size + x;
    if (grid[to] || solution[to] || (style == Style::openCenter && y >= 8 && y <= 11 && x >= 8 && x <= 11)) continue;
    bool touching = false;
    for (int next : board.neighbors[to]) if (next != from && grid[next]) touching = true;
    if (touching) continue;
    const int oldValue = grid[from];
    const int value = style == Style::noSmallClues && random.unit() < .50
      ? std::clamp(oldValue + random.index(5) - 2, 3, 9) : oldValue;
    grid[from] = 0; grid[to] = value;
    proof = analyze(board, grid, limited(deadline, 20), &solution);
    const int nextScore = proof.status == Status::unique ? shapeScore(proof.solution) : -1;
    if (nextScore < 0 || (nextScore < score && random.unit() > .08)) { grid[to] = 0; grid[from] = oldValue; continue; }
    score = nextScore; solution = std::move(proof.solution); positions[id] = to; accepted++;
    if (accepted < 6 || score < minimumScore) continue;
    std::vector<int> rows(board.size), columns(board.size);
    for (int cell : positions) { rows[cell / board.size]++; columns[cell % board.size]++; }
    if (*std::max_element(rows.begin(), rows.end()) <= positions.size() * .18
      && *std::max_element(columns.begin(), columns.end()) <= positions.size() * .18) return grid;
  }
  return {};
}
} // namespace

std::vector<int> generate(const Board& board, std::mt19937& engine, Deadline deadline, Style style) {
  Random random{engine};
  if (style > Style::noOnes) {
    auto walked = walkClues(board, random, limited(deadline, 8000), style);
    if (!walked.empty()) return walked;
  }

  if (style == Style::openCenter || style == Style::cornerClues) {
    const int width = std::max(1, board.size / 5), start = (board.size - width) / 2;
    while (!expired(deadline)) {
      auto grid = generate(board, engine, deadline, Style::wideSea);
      if (grid.empty()) return {};
      bool centerEmpty = true;
      std::array<bool,4> corners{};
      for (int cell = 0; cell < board.area; cell++) if (grid[cell]) {
        const int y = cell / board.size, x = cell % board.size;
        if (y >= start && y < start + width && x >= start && x < start + width) centerEmpty = false;
        if (y < width && x < width) corners[0] = true;
        if (y < width && x >= board.size-width) corners[1] = true;
        if (y >= board.size-width && x < width) corners[2] = true;
        if (y >= board.size-width && x >= board.size-width) corners[3] = true;
      }
      if (style == Style::openCenter ? centerEmpty : std::all_of(corners.begin(),corners.end(),[](bool present){return present;})) return grid;
    }
    return {};
  }
  for (int attempt = 0; attempt < 400 && !expired(deadline); attempt++) {
    const double styleDraw = random.unit();
    const Style selectedStyle = style == Style::mixed
      ? (styleDraw < .60 ? Style::balanced : styleDraw < .90 ? Style::fewOnes : Style::noOnes)
      : style;
    auto islands = createLayout(board, random, deadline, selectedStyle);
    if (islands.empty() || !balanced(board.size, islands, selectedStyle)) continue;
    for (int revision = 0; revision < 6 && !expired(deadline); revision++) {
      auto local = localAlternatives(board, islands);
      for (int step = 0; step < 90 && !local.conflicts.empty() && !expired(deadline); step++) {
        const auto target = local.conflicts[random.index(local.conflicts.size())];
        auto candidate = editLayout(board, islands, target.from, random, random.unit() < .25 ? &target : nullptr);
        if (candidate.empty() || !balanced(board.size, candidate, selectedStyle)) continue;
        auto next = localAlternatives(board, candidate);
        if (next.conflicts.size() > local.conflicts.size() && random.unit() >= .05) continue;
        islands = std::move(candidate);
        local = std::move(next);
      }
      if (!local.conflicts.empty()) break;
      auto result = tryClues(board, islands, local.forced, random, deadline, selectedStyle);
      if (!result.grid.empty()) return expired(deadline) ? std::vector<int>{} : result.grid;
      if (result.focus < 0) break;
      Islands edited;
      for (int move = 0; move < 28 && edited.empty() && !expired(deadline); move++) {
        auto candidate = editLayout(board, islands, result.focus, random);
        if (!candidate.empty() && balanced(board.size, candidate, selectedStyle)) edited = std::move(candidate);
      }
      if (edited.empty()) break;
      islands = std::move(edited);
    }
  }
  return {};
}
} // namespace nurikabe
