#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <numbers>
#include <numeric>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <vector>

#include "sketch/sketch.hpp"

namespace inkcast::sketch {

namespace {

/** Neighbour k of a pixel is bit k of its neighbourhood: N, NE, E, SE, S, SW, W, NW, clockwise. */
constexpr int north = 0;
constexpr int east = 2;
constexpr int south = 4;
constexpr int west = 6;

/** What each of the 256 neighbourhoods allows, worked out once. */
struct Neighbourhoods {
  std::array<std::uint8_t, 256> count{};
  /** Zhang-Suen's two sub-iterations: the pixel is on the edge of the ink and may be peeled off. */
  std::array<bool, 256> peel_first{};
  std::array<bool, 256> peel_second{};
  /** The pixel is the inside corner of a staircase and can go without cutting or joining anything. */
  std::array<bool, 256> stair{};
};

const Neighbourhoods& neighbourhoods() {
  static const Neighbourhoods built = [] {
    Neighbourhoods table;
    for (int mask = 0; mask < 256; ++mask) {
      const auto set = [mask](int k) { return ((mask >> (k & 7)) & 1) != 0; };
      int count = 0;
      int rises = 0;
      for (int k = 0; k < 8; ++k) {
        count += set(k) ? 1 : 0;
        rises += !set(k) && set(k + 1) ? 1 : 0;
      }
      // Pieces of the neighbourhood that touch: next to each other round the ring, or two side
      // neighbours across a corner (N and E touch diagonally).
      std::array<int, 8> piece{};
      std::iota(piece.begin(), piece.end(), 0);
      for (int round = 0; round < 8; ++round) {
        for (int k = 0; k < 8; ++k) {
          for (const int step : {1, 2}) {
            const int other = (k + step) & 7;
            if (set(k) && set(other) && (step == 1 || k % 2 == 0)) {
              const auto a = static_cast<std::size_t>(k);
              const auto b = static_cast<std::size_t>(other);
              piece[a] = piece[b] = std::min(piece[a], piece[b]);
            }
          }
        }
      }
      int pieces = 0;
      for (int k = 0; k < 8; ++k) {
        pieces += set(k) && piece[static_cast<std::size_t>(k)] == k ? 1 : 0;
      }
      const bool n = set(north);
      const bool e = set(east);
      const bool s = set(south);
      const bool w = set(west);
      const bool peelable = count >= 2 && count <= 6 && rises == 1;
      const auto index = static_cast<std::size_t>(mask);
      table.count[index] = static_cast<std::uint8_t>(count);
      table.peel_first[index] = peelable && !(n && e && s) && !(e && s && w);
      table.peel_second[index] = peelable && !(n && e && w) && !(n && s && w);
      table.stair[index] =
          pieces == 1 && count >= 2 && !(n && e && s && w) && ((n && e) || (e && s) || (s && w) || (w && n));
    }
    return table;
  }();
  return built;
}

/**
 * The ink's bounding box with a blank border of one pixel, so every pixel's neighbours can be read
 * without checks. Bit 0 of a pixel is ink; the other bits are working marks of the steps below.
 */
struct Canvas {
  static constexpr std::uint8_t inked = 1;
  /** Thinning: the pixel waits to be looked at by the first or second sub-iteration. */
  static constexpr std::uint8_t first_queue = 2;
  static constexpr std::uint8_t second_queue = 4;
  /** Filling pinholes: paper known to be part of something big, and paper being searched. */
  static constexpr std::uint8_t big_paper = 8;
  static constexpr std::uint8_t searching = 16;
  /** Building the graph: a node pixel, and a pixel already on an edge. */
  static constexpr std::uint8_t node = 32;
  static constexpr std::uint8_t seen = 64;

  int left = 0;
  int top = 0;
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> bits;
  /** The index offsets of the eight neighbours, in neighbourhood order. */
  std::array<int, 8> step{};

  [[nodiscard]] bool has(int i, std::uint8_t mark) const { return (bits[static_cast<std::size_t>(i)] & mark) != 0; }
  [[nodiscard]] bool ink(int i) const { return has(i, inked); }
  void mark(int i, std::uint8_t mark) { bits[static_cast<std::size_t>(i)] |= mark; }
  void unmark(int i, std::uint8_t mark) { bits[static_cast<std::size_t>(i)] &= static_cast<std::uint8_t>(~mark); }
  [[nodiscard]] std::uint8_t around(int i) const {
    unsigned mask = 0;
    for (std::size_t k = 0; k < 8; ++k) {
      mask |= ink(i + step[k]) ? 1U << k : 0U;
    }
    return static_cast<std::uint8_t>(mask);
  }
  [[nodiscard]] double x(int i) const { return i % width; }
  [[nodiscard]] double y(int i) const { return i / width; }
  [[nodiscard]] double distance(int a, int b) const { return std::hypot(x(a) - x(b), y(a) - y(b)); }
  /** Where pixel i is in the bitmap. */
  [[nodiscard]] Point point(int i) const { return {x(i) - 1 + left, y(i) - 1 + top}; }
};

/** The ink copied into a canvas, and its pixels in raster order; false when there is none. */
bool canvas_of(const Bitmap& ink, Canvas& canvas, std::vector<int>& pixels) {
  const auto row = [&](int y) {
    return ink.bits.subspan(static_cast<std::size_t>(y) * static_cast<std::size_t>(ink.width),
                            static_cast<std::size_t>(ink.width));
  };
  const auto is_ink = [](std::uint8_t value) { return value != 0; };
  int left = ink.width;
  int top = -1;
  int right = -1;
  int bottom = -1;
  for (int y = 0; y < ink.height; ++y) {
    const auto values = row(y);
    const auto first = std::ranges::find_if(values, is_ink);
    if (first == values.end()) {
      continue;
    }
    const auto last = std::ranges::find_if(values.rbegin(), values.rend(), is_ink);
    left = std::min(left, static_cast<int>(first - values.begin()));
    right = std::max(right, static_cast<int>(values.rend() - last) - 1);
    top = top < 0 ? y : top;
    bottom = y;
  }
  if (right < 0) {
    return false;
  }
  canvas.left = left;
  canvas.top = top;
  canvas.width = right - left + 3;
  canvas.height = bottom - top + 3;
  canvas.bits.assign(static_cast<std::size_t>(canvas.width) * static_cast<std::size_t>(canvas.height), 0);
  for (int y = top; y <= bottom; ++y) {
    const auto values = row(y);
    const int start = (y - top + 1) * canvas.width + 1 - left;
    for (int x = left; x <= right; ++x) {
      if (values[static_cast<std::size_t>(x)] != 0) {
        canvas.bits[static_cast<std::size_t>(start + x)] = Canvas::inked;
        pixels.push_back(start + x);
      }
    }
  }
  const int w = canvas.width;
  canvas.step = {-w, -w + 1, 1, w + 1, w, w - 1, -1, -w - 1};
  return true;
}

/**
 * Fills pinholes: paper enclosed by ink and no bigger than a square the pen's width across, as
 * between two strokes drawn side by side, which would thin to a ladder of tiny loops. The filled
 * pixels join `pixels`, which stay in raster order.
 */
void fill_pinholes(Canvas& canvas, std::vector<int>& pixels) {
  const int w = canvas.width;
  // The pen's width, roughly: twice the ink over its edge pixels.
  int edge = 0;
  for (const int i : pixels) {
    edge += canvas.ink(i - 1) && canvas.ink(i + 1) && canvas.ink(i - w) && canvas.ink(i + w) ? 0 : 1;
  }
  const double pen = 2.0 * static_cast<double>(pixels.size()) / std::max(1, edge);
  const auto biggest = static_cast<std::size_t>(std::max(2.0, std::ceil(pen * pen)));
  // The border reaches round the outside. Search the paper next to each ink pixel, giving up as
  // soon as the search grows too big or meets paper already known to be big.
  for (int x = 0; x < w; ++x) {
    canvas.mark(x, Canvas::big_paper);
    canvas.mark(w * (canvas.height - 1) + x, Canvas::big_paper);
  }
  for (int y = 0; y < canvas.height; ++y) {
    canvas.mark(y * w, Canvas::big_paper);
    canvas.mark(y * w + w - 1, Canvas::big_paper);
  }
  std::vector<int> hole;
  std::vector<int> filled;
  for (const int i : pixels) {
    for (const int start : {i - 1, i + 1, i - w, i + w}) {
      if (canvas.has(start, Canvas::inked | Canvas::big_paper)) {
        continue;
      }
      hole.assign(1, start);
      canvas.mark(start, Canvas::searching);
      bool too_big = false;
      for (std::size_t k = 0; k < hole.size() && !too_big; ++k) {
        for (const int next : {hole[k] - 1, hole[k] + 1, hole[k] - w, hole[k] + w}) {
          if (canvas.has(next, Canvas::inked | Canvas::searching)) {
            continue;
          }
          if (canvas.has(next, Canvas::big_paper) || hole.size() == biggest) {
            too_big = true;
            break;
          }
          canvas.mark(next, Canvas::searching);
          hole.push_back(next);
        }
      }
      for (const int pixel : hole) {
        canvas.bits[static_cast<std::size_t>(pixel)] = too_big ? Canvas::big_paper : Canvas::inked;
        if (!too_big) {
          filled.push_back(pixel);
        }
      }
    }
  }
  if (!filled.empty()) {
    pixels.insert(pixels.end(), filled.begin(), filled.end());
    std::ranges::sort(pixels);
  }
}

/** Each ink pixel's distance to the paper, three to a pixel (a 3-4 chamfer distance transform). */
std::vector<std::uint16_t> paper_distance(const Canvas& canvas, const std::vector<int>& pixels) {
  std::vector<std::uint16_t> distance(canvas.bits.size(), 0);
  const int far = std::min(60000, 3 * (canvas.width + canvas.height));
  for (const int i : pixels) {
    distance[static_cast<std::size_t>(i)] = static_cast<std::uint16_t>(far);
  }
  const int w = canvas.width;
  const auto relax = [&](int i, std::initializer_list<int> steps, std::initializer_list<int> costs) {
    int best = distance[static_cast<std::size_t>(i)];
    for (auto step = steps.begin(), cost = costs.begin(); step != steps.end(); ++step, ++cost) {
      best = std::min(best, distance[static_cast<std::size_t>(i + *step)] + *cost);
    }
    distance[static_cast<std::size_t>(i)] = static_cast<std::uint16_t>(best);
  };
  // Paper is 0, so only the ink needs passes: forwards in raster order, then backwards.
  for (const int i : pixels) {
    relax(i, {-1, -w, -w - 1, -w + 1}, {3, 3, 4, 4});
  }
  for (auto i = pixels.rbegin(); i != pixels.rend(); ++i) {
    relax(*i, {1, w, w + 1, w - 1}, {3, 3, 4, 4});
  }
  return distance;
}

/**
 * Thins the canvas's ink to lines one pixel wide: Zhang-Suen, then staircases cut to diagonals.
 * Returns the lines' pixels in raster order.
 */
std::vector<int> thin(Canvas& canvas, const std::vector<int>& pixels) {
  const auto& table = neighbourhoods();
  // Each sub-iteration looks only at pixels whose neighbourhood changed since it last looked at
  // them, which gives the same result as looking at every pixel every time.
  std::vector<int> first_queue;
  std::vector<int> second_queue;
  for (const int i : pixels) {
    if (canvas.around(i) != 0xFF) {
      canvas.mark(i, Canvas::first_queue | Canvas::second_queue);
      first_queue.push_back(i);
      second_queue.push_back(i);
    }
  }
  std::vector<int> doomed;
  for (bool second = false; !first_queue.empty() || !second_queue.empty(); second = !second) {
    auto& queue = second ? second_queue : first_queue;
    const auto& peel = second ? table.peel_second : table.peel_first;
    doomed.clear();
    for (const int i : queue) {
      canvas.unmark(i, second ? Canvas::second_queue : Canvas::first_queue);
      if (canvas.ink(i) && peel[canvas.around(i)]) {
        doomed.push_back(i);
      }
    }
    queue.clear();
    for (const int i : doomed) {
      canvas.bits[static_cast<std::size_t>(i)] = 0;
    }
    for (const int i : doomed) {
      for (const int step : canvas.step) {
        const int next = i + step;
        if (!canvas.ink(next)) {
          continue;
        }
        if (!canvas.has(next, Canvas::first_queue)) {
          canvas.mark(next, Canvas::first_queue);
          first_queue.push_back(next);
        }
        if (!canvas.has(next, Canvas::second_queue)) {
          canvas.mark(next, Canvas::second_queue);
          second_queue.push_back(next);
        }
      }
    }
  }
  std::vector<int> line;
  std::ranges::copy_if(pixels, std::back_inserter(line), [&](int i) { return canvas.ink(i); });
  // Zhang-Suen leaves L-shaped steps on diagonals, where a pixel would have three neighbours and look like a junction.
  for (const int i : line) {
    if (table.stair[canvas.around(i)]) {
      canvas.bits[static_cast<std::size_t>(i)] = 0;
    }
  }
  std::erase_if(line, [&](int i) { return !canvas.ink(i); });
  return line;
}

double path_length(const Canvas& canvas, const std::vector<int>& path) {
  double length = 0;
  for (std::size_t i = 1; i < path.size(); ++i) {
    length += canvas.distance(path[i - 1], path[i]);
  }
  return length;
}

struct Direction {
  double x = 0;
  double y = 0;
};

/** The unit direction out of the path at one end, seen from `span` pixels in. */
Direction heading(const Canvas& canvas, const std::vector<int>& path, bool at_start, int span) {
  const auto last = static_cast<int>(path.size()) - 1;
  const int k = std::min(span, last);
  const int end = path[static_cast<std::size_t>(at_start ? 0 : last)];
  const int inner = path[static_cast<std::size_t>(at_start ? k : last - k)];
  const double dx = canvas.x(end) - canvas.x(inner);
  const double dy = canvas.y(end) - canvas.y(inner);
  const double length = std::hypot(dx, dy);
  return length > 0 ? Direction{dx / length, dy / length} : Direction{};
}

/** A line between two nodes, or a loop with no node at all (`from` and `to` are then -1). */
struct Edge {
  int from = -1;
  int to = -1;
  std::vector<int> path;
  double length = 0;
  bool alive = true;
};

/** The thinned ink as nodes (line ends and merged junctions) and the lines between them. */
struct Graph {
  std::vector<Edge> edges;
  /** For each node, the edges ending there; a loop from the node back to it is listed twice. */
  std::vector<std::vector<int>> at;

  void add(const Canvas& canvas, Edge edge) {
    edge.length = path_length(canvas, edge.path);
    const auto id = static_cast<int>(edges.size());
    if (edge.from >= 0) {
      at[static_cast<std::size_t>(edge.from)].push_back(id);
      at[static_cast<std::size_t>(edge.to)].push_back(id);
    }
    edges.push_back(std::move(edge));
  }

  [[nodiscard]] std::size_t degree(int node) const { return at[static_cast<std::size_t>(node)].size(); }

  void remove(int id) {
    auto& edge = edges[static_cast<std::size_t>(id)];
    edge.alive = false;
    for (const int node : {edge.from, edge.to}) {
      if (node >= 0) {
        auto& list = at[static_cast<std::size_t>(node)];
        list.erase(std::ranges::find(list, id));
      }
    }
  }

  /** Joins the two edges at a node with nothing else there into one: the node is a bend, not a junction. */
  void pass_through(const Canvas& canvas, int node) {
    auto& list = at[static_cast<std::size_t>(node)];
    const int first = list[0];
    const int second = list[1];
    if (first == second) {
      // A loop from the node back to it, and nothing else: a loop with no node.
      list.clear();
      auto& loop = edges[static_cast<std::size_t>(first)];
      loop.from = loop.to = -1;
      return;
    }
    Edge a = edges[static_cast<std::size_t>(first)];
    Edge b = edges[static_cast<std::size_t>(second)];
    if (a.to != node) {
      std::ranges::reverse(a.path);
      std::swap(a.from, a.to);
    }
    if (b.from != node) {
      std::ranges::reverse(b.path);
      std::swap(b.from, b.to);
    }
    remove(first);
    remove(second);
    Edge joined{.from = a.from, .to = b.to, .path = std::move(a.path), .length = 0, .alive = true};
    const auto skip = static_cast<std::ptrdiff_t>(b.path.front() == joined.path.back() ? 1 : 0);
    joined.path.insert(joined.path.end(), b.path.begin() + skip, b.path.end());
    add(canvas, std::move(joined));
  }
};

/**
 * Builds the graph of the thinned lines. Junction pixels within a stroke width of each other are
 * one node: `width`, or the ink's own width there where it is thicker, as where lines cross.
 */
Graph graph_of(Canvas& canvas, const std::vector<int>& line, const std::vector<std::uint16_t>& to_paper, double width) {
  const auto& table = neighbourhoods();
  std::unordered_map<int, int> node_at;
  std::vector<int> junctions;
  int nodes = 0;
  for (const int i : line) {
    const int count = table.count[canvas.around(i)];
    if (count >= 3) {
      junctions.push_back(i);
    } else if (count == 1) {
      node_at[i] = nodes++;
      canvas.mark(i, Canvas::node);
    }
  }
  // Bucket the junction pixels in cells as big as the widest reach, and join each to the close
  // ones in its own and the next cells.
  const auto reach = [&](int i) { return std::max(width, 2.0 * to_paper[static_cast<std::size_t>(i)] / 3); };
  double widest = width;
  for (const int i : junctions) {
    widest = std::max(widest, reach(i));
  }
  std::vector<int> group(junctions.size());
  std::iota(group.begin(), group.end(), 0);
  const auto find = [&](int j) {
    while (group[static_cast<std::size_t>(j)] != j) {
      j = group[static_cast<std::size_t>(j)] = group[static_cast<std::size_t>(group[static_cast<std::size_t>(j)])];
    }
    return j;
  };
  const int cell = static_cast<int>(std::ceil(widest));
  const int columns = canvas.width / cell + 1;
  const int rows = canvas.height / cell + 1;
  std::vector<int> first(static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows), -1);
  std::vector<int> next(junctions.size(), -1);
  for (int j = 0; j < static_cast<int>(junctions.size()); ++j) {
    const int i = junctions[static_cast<std::size_t>(j)];
    const int cx = static_cast<int>(canvas.x(i)) / cell;
    const int cy = static_cast<int>(canvas.y(i)) / cell;
    for (int y = std::max(0, cy - 1); y <= std::min(rows - 1, cy + 1); ++y) {
      for (int x = std::max(0, cx - 1); x <= std::min(columns - 1, cx + 1); ++x) {
        for (int o = first[static_cast<std::size_t>(y * columns + x)]; o >= 0; o = next[static_cast<std::size_t>(o)]) {
          const int other = junctions[static_cast<std::size_t>(o)];
          const double merge = std::max(reach(i), reach(other));
          if (std::abs(canvas.x(other) - canvas.x(i)) <= merge && std::abs(canvas.y(other) - canvas.y(i)) <= merge) {
            group[static_cast<std::size_t>(find(j))] = find(o);
          }
        }
      }
    }
    auto& head = first[static_cast<std::size_t>(cy * columns + cx)];
    next[static_cast<std::size_t>(j)] = head;
    head = j;
  }
  std::vector<int> node_of_group(junctions.size(), -1);
  for (int j = 0; j < static_cast<int>(junctions.size()); ++j) {
    auto& node = node_of_group[static_cast<std::size_t>(find(j))];
    if (node < 0) {
      node = nodes++;
    }
    node_at[junctions[static_cast<std::size_t>(j)]] = node;
    canvas.mark(junctions[static_cast<std::size_t>(j)], Canvas::node);
  }

  Graph graph;
  graph.at.resize(static_cast<std::size_t>(nodes));
  const auto node = [&](int i) { return canvas.has(i, Canvas::node) ? node_at.at(i) : -1; };
  // Pixels between nodes have exactly two neighbours, so the way on is the one not come from.
  const auto next_along = [&](int here, int previous) {
    for (const int step : canvas.step) {
      if (here + step != previous && canvas.ink(here + step)) {
        return here + step;
      }
    }
    return -1;
  };
  for (const int start : line) {
    if (node(start) < 0) {
      continue;
    }
    for (const int step : canvas.step) {
      int here = start + step;
      if (!canvas.ink(here) || canvas.has(here, Canvas::node | Canvas::seen)) {
        continue;
      }
      Edge edge{.from = node(start), .to = -1, .path = {start}, .length = 0, .alive = true};
      int previous = start;
      while (here >= 0 && !canvas.has(here, Canvas::node)) {
        canvas.mark(here, Canvas::seen);
        edge.path.push_back(here);
        const int after = next_along(here, previous);
        previous = here;
        here = after;
      }
      if (here >= 0) {
        edge.path.push_back(here);
        edge.to = node(here);
        graph.add(canvas, std::move(edge));
      }
    }
  }
  // What's left is loops with no node at all, such as a clean circle.
  for (const int start : line) {
    if (canvas.has(start, Canvas::node | Canvas::seen)) {
      continue;
    }
    Edge loop;
    int previous = -1;
    for (int here = start; here >= 0 && !canvas.has(here, Canvas::seen);) {
      canvas.mark(here, Canvas::seen);
      loop.path.push_back(here);
      const int after = next_along(here, previous);
      previous = here;
      here = after;
    }
    graph.add(canvas, std::move(loop));
  }
  return graph;
}

/** A traced stroke as canvas pixels. */
struct Traced {
  std::vector<int> path;
  bool loop = false;
  double length = 0;
};

/** Pairs the edge ends at each junction by good continuation, straightest first, and chains the pairs into strokes. */
std::vector<Traced> assemble(const Canvas& canvas, const Graph& graph, double max_turn_degrees, int span) {
  const auto& edges = graph.edges;
  // End 2e is edge e's start, 2e + 1 its end.
  std::vector<int> partner(2 * edges.size(), -1);
  const double min_straightness = std::cos(max_turn_degrees * std::numbers::pi / 180);
  for (int node = 0; node < static_cast<int>(graph.at.size()); ++node) {
    const auto& list = graph.at[static_cast<std::size_t>(node)];
    if (list.size() < 3) {
      continue;
    }
    std::vector<int> ends;
    for (const int id : list) {
      const bool start_taken = std::ranges::find(ends, 2 * id) != ends.end();
      ends.push_back(edges[static_cast<std::size_t>(id)].from == node && !start_taken ? 2 * id : 2 * id + 1);
    }
    std::vector<Direction> into;
    for (const int end : ends) {
      into.push_back(heading(canvas, edges[static_cast<std::size_t>(end / 2)].path, end % 2 == 0, span));
    }
    std::vector<std::tuple<double, int, int>> pairs;
    for (std::size_t a = 0; a < ends.size(); ++a) {
      for (std::size_t b = a + 1; b < ends.size(); ++b) {
        // 1 when straight on: one line enters the junction the way the other leaves it.
        const double straightness = -(into[a].x * into[b].x + into[a].y * into[b].y);
        if (straightness >= min_straightness) {
          pairs.emplace_back(straightness, ends[a], ends[b]);
        }
      }
    }
    std::ranges::sort(pairs, std::greater{});
    for (const auto& [straightness, a, b] : pairs) {
      if (partner[static_cast<std::size_t>(a)] < 0 && partner[static_cast<std::size_t>(b)] < 0) {
        partner[static_cast<std::size_t>(a)] = b;
        partner[static_cast<std::size_t>(b)] = a;
      }
    }
  }
  for (int id = 0; id < static_cast<int>(edges.size()); ++id) {
    if (edges[static_cast<std::size_t>(id)].from < 0) {
      partner[static_cast<std::size_t>(2 * id)] = 2 * id + 1;
      partner[static_cast<std::size_t>(2 * id + 1)] = 2 * id;
    }
  }

  std::vector<std::uint8_t> used(edges.size(), 0);
  const auto walk = [&](int id, bool forward) {
    Traced stroke;
    const auto append = [&](auto begin, auto end) {
      if (!stroke.path.empty() && *begin == stroke.path.back()) {
        ++begin;
      }
      stroke.path.insert(stroke.path.end(), begin, end);
    };
    while (used[static_cast<std::size_t>(id)] == 0) {
      used[static_cast<std::size_t>(id)] = 1;
      const auto& path = edges[static_cast<std::size_t>(id)].path;
      if (forward) {
        append(path.begin(), path.end());
      } else {
        append(path.rbegin(), path.rend());
      }
      const int next = partner[static_cast<std::size_t>(2 * id + (forward ? 1 : 0))];
      if (next < 0) {
        return stroke;
      }
      id = next / 2;
      forward = next % 2 == 0;
    }
    stroke.loop = true;
    if (stroke.path.size() > 1 && stroke.path.front() == stroke.path.back()) {
      stroke.path.pop_back();
    }
    return stroke;
  };
  std::vector<Traced> strokes;
  // Open strokes start at ends with no partner; what's left is closed loops.
  for (int end = 0; end < static_cast<int>(partner.size()); ++end) {
    const auto id = static_cast<std::size_t>(end / 2);
    if (edges[id].alive && used[id] == 0 && partner[static_cast<std::size_t>(end)] < 0) {
      strokes.push_back(walk(end / 2, end % 2 == 0));
    }
  }
  for (int id = 0; id < static_cast<int>(edges.size()); ++id) {
    if (edges[static_cast<std::size_t>(id)].alive && used[static_cast<std::size_t>(id)] == 0) {
      strokes.push_back(walk(id, true));
    }
  }
  for (auto& stroke : strokes) {
    stroke.length = path_length(canvas, stroke.path);
  }
  return strokes;
}

/**
 * Whether an end heading `out` points at a spot (dx, dy) away: ahead of it, and off its line by no
 * more than `tan_angle` of the way there, or by the pen's width, since across a gap of a pixel or
 * two the angle means little.
 */
bool aims_at(Direction out, double dx, double dy, double tan_angle, double width) {
  const double ahead = out.x * dx + out.y * dy;
  const double across = std::abs(out.x * dy - out.y * dx);
  return ahead > 0 && across <= std::max(ahead * tan_angle, width);
}

/** Joins open strokes whose ends point at each other across a small gap, closest pair first. */
std::vector<Traced> bridge(const Canvas& canvas, std::vector<Traced> strokes, double width, double max_gap,
                           double max_angle_degrees, int span) {
  // End 2s is stroke s's start, 2s + 1 its end.
  const auto stroke_of = [&](int end) -> const Traced& { return strokes[static_cast<std::size_t>(end / 2)]; };
  const auto end_pixel = [&](int end) {
    return end % 2 == 0 ? stroke_of(end).path.front() : stroke_of(end).path.back();
  };
  const auto ends = static_cast<int>(2 * strokes.size());
  std::vector<Direction> out;
  for (int end = 0; end < ends; ++end) {
    out.push_back(heading(canvas, stroke_of(end).path, end % 2 == 0, span));
  }
  const double angle = max_angle_degrees * std::numbers::pi / 180;
  std::vector<std::tuple<double, int, int>> gaps;
  for (int a = 0; a < ends; ++a) {
    for (int b = a + 1; b < ends; ++b) {
      if (a / 2 == b / 2 || stroke_of(a).loop || stroke_of(b).loop) {
        continue;
      }
      const double dx = canvas.x(end_pixel(b)) - canvas.x(end_pixel(a));
      const double dy = canvas.y(end_pixel(b)) - canvas.y(end_pixel(a));
      if (std::abs(dx) > max_gap || std::abs(dy) > max_gap) {
        continue;
      }
      const double gap = std::hypot(dx, dy);
      const auto& from_a = out[static_cast<std::size_t>(a)];
      const auto& from_b = out[static_cast<std::size_t>(b)];
      // Each end points at the other, and so the line turns by no more than twice the angle.
      if (gap <= max_gap && aims_at(from_a, dx, dy, std::tan(angle), width) &&
          aims_at(from_b, -dx, -dy, std::tan(angle), width) &&
          -(from_a.x * from_b.x + from_a.y * from_b.y) >= std::cos(2 * angle)) {
        gaps.emplace_back(gap, a, b);
      }
    }
  }
  if (gaps.empty()) {
    return strokes;
  }
  std::ranges::sort(gaps);
  std::vector<int> link(out.size(), -1);
  std::vector<int> group(strokes.size());
  std::iota(group.begin(), group.end(), 0);
  const auto find = [&](int s) {
    while (group[static_cast<std::size_t>(s)] != s) {
      s = group[static_cast<std::size_t>(s)] = group[static_cast<std::size_t>(group[static_cast<std::size_t>(s)])];
    }
    return s;
  };
  for (const auto& [gap, a, b] : gaps) {
    if (link[static_cast<std::size_t>(a)] < 0 && link[static_cast<std::size_t>(b)] < 0 && find(a / 2) != find(b / 2)) {
      link[static_cast<std::size_t>(a)] = b;
      link[static_cast<std::size_t>(b)] = a;
      group[static_cast<std::size_t>(find(a / 2))] = find(b / 2);
    }
  }
  // Each chain of linked strokes runs from one free end to another.
  std::vector<Traced> joined;
  std::vector<std::uint8_t> used(strokes.size(), 0);
  for (int start = 0; start < ends; ++start) {
    if (used[static_cast<std::size_t>(start / 2)] != 0 || link[static_cast<std::size_t>(start)] >= 0) {
      continue;
    }
    Traced chain{.path = {}, .loop = stroke_of(start).loop, .length = 0};
    for (int end = start; end >= 0;) {
      const auto& stroke = stroke_of(end);
      used[static_cast<std::size_t>(end / 2)] = 1;
      if (end % 2 == 0) {
        chain.path.insert(chain.path.end(), stroke.path.begin(), stroke.path.end());
      } else {
        chain.path.insert(chain.path.end(), stroke.path.rbegin(), stroke.path.rend());
      }
      chain.length += stroke.length;
      const int exit = end ^ 1;
      end = link[static_cast<std::size_t>(exit)];
      if (end >= 0) {
        chain.length += canvas.distance(end_pixel(exit), end_pixel(end));
      }
    }
    joined.push_back(std::move(chain));
  }
  return joined;
}

/**
 * Whether an open stroke comes back round to where it started: one end within a closing distance
 * of the stroke's other third, so a circle whose end runs on past its start counts. The closing
 * distance is 3 pen widths, or a tenth of the stroke's size for a big shape whose corner doesn't
 * quite meet. A stroke under 8 widths long is a hook, not a loop.
 */
bool comes_round(const Canvas& canvas, const Traced& stroke, double width) {
  if (stroke.length < 8 * width) {
    return false;
  }
  double left = canvas.x(stroke.path[0]);
  double right = left;
  double top = canvas.y(stroke.path[0]);
  double bottom = top;
  for (const int i : stroke.path) {
    left = std::min(left, canvas.x(i));
    right = std::max(right, canvas.x(i));
    top = std::min(top, canvas.y(i));
    bottom = std::max(bottom, canvas.y(i));
  }
  const double reach = std::max(3 * width, (right - left + bottom - top) / 20);
  const std::size_t third = stroke.path.size() / 3;
  for (std::size_t k = 0; k < third; ++k) {
    if (canvas.distance(stroke.path.front(), stroke.path[stroke.path.size() - 1 - k]) <= reach ||
        canvas.distance(stroke.path.back(), stroke.path[k]) <= reach) {
      return true;
    }
  }
  return false;
}

}  // namespace

Tracing Tracer::trace(const Bitmap& ink) const {
  Canvas canvas;
  std::vector<int> pixels;
  if (!canvas_of(ink, canvas, pixels)) {
    return {};
  }
  fill_pinholes(canvas, pixels);
  const auto to_paper = paper_distance(canvas, pixels);
  const auto line = thin(canvas, pixels);
  // Twice the median distance from the thinned line to the paper.
  std::vector<int> along;
  along.reserve(line.size());
  for (const int i : line) {
    along.push_back(to_paper[static_cast<std::size_t>(i)]);
  }
  double width = 2;
  if (!along.empty()) {
    const auto middle = along.begin() + static_cast<std::ptrdiff_t>(along.size() / 2);
    std::nth_element(along.begin(), middle, along.end());
    width = std::max(2.0, 2.0 * *middle / 3);
  }
  Tracing tracing{.strokes = {}, .stroke_width = width};
  if (line.empty()) {
    return tracing;
  }

  Graph graph = graph_of(canvas, line, to_paper, width);
  // Loops shorter than a ring round a hole the stroke's width across are knots thinning ties in
  // the ink, round pinholes and inside junctions.
  for (int id = 0; id < static_cast<int>(graph.edges.size()); ++id) {
    auto& edge = graph.edges[static_cast<std::size_t>(id)];
    if (edge.length >= 2 * std::numbers::pi * width) {
      continue;
    }
    if (edge.from < 0) {
      edge.alive = false;
    } else if (edge.from == edge.to) {
      graph.remove(id);
    }
  }
  for (int node = 0; node < static_cast<int>(graph.at.size()); ++node) {
    if (graph.degree(node) == 2) {
      graph.pass_through(canvas, node);
    }
  }
  // Prune spurs, shortest first: a short branch with a free end at one end and a junction at the other.
  const double max_spur = max_spur_widths * width;
  while (true) {
    int spur = -1;
    for (int id = 0; id < static_cast<int>(graph.edges.size()); ++id) {
      const auto& edge = graph.edges[static_cast<std::size_t>(id)];
      if (edge.alive && edge.from >= 0 && edge.from != edge.to && edge.length < max_spur &&
          (graph.degree(edge.from) == 1) != (graph.degree(edge.to) == 1) &&
          (spur < 0 || edge.length < graph.edges[static_cast<std::size_t>(spur)].length)) {
        spur = id;
      }
    }
    if (spur < 0) {
      break;
    }
    const auto& edge = graph.edges[static_cast<std::size_t>(spur)];
    const int junction = graph.degree(edge.from) == 1 ? edge.to : edge.from;
    graph.remove(spur);
    if (graph.degree(junction) == 2) {
      graph.pass_through(canvas, junction);
    }
  }

  const int span = std::max(6, static_cast<int>(std::lround(3 * width)));
  auto strokes = assemble(canvas, graph, max_turn_degrees, span);
  std::erase_if(strokes, [&](const Traced& stroke) {
    return stroke.length < (stroke.loop ? 2 * std::numbers::pi : min_length_widths) * width;
  });
  strokes = bridge(canvas, std::move(strokes), width, max_gap_widths * width, max_gap_angle_degrees, span);
  std::ranges::sort(strokes, [](const Traced& a, const Traced& b) { return a.length > b.length; });

  for (const auto& traced : strokes) {
    Stroke stroke;
    stroke.points.reserve(traced.path.size());
    for (const int i : traced.path) {
      stroke.points.push_back(canvas.point(i));
    }
    stroke.closed = traced.loop || comes_round(canvas, traced, width);
    tracing.strokes.push_back(std::move(stroke));
  }
  return tracing;
}

}  // namespace inkcast::sketch
