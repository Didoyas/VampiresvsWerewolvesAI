// bots.cpp - see bots.h

#include "bots.h"

#include <algorithm>
#include <set>
#include <utility>

// Random legal turn (see bots.h): groups in random order, random parts sent to
// random neighbours, never using a target cell as a source

Turn random_turn(const State& s, std::mt19937& rng) {
    std::vector<const Cell*> ours;
    for (const Cell& c : s.cells)
        if (c.us > 0) ours.push_back(&c);
    std::shuffle(ours.begin(), ours.end(), rng);

    std::set<std::pair<int, int>> sources, targets;
    Turn turn;

    for (std::size_t i = 0; i < ours.size(); ++i) {
        const Cell& c = *ours[i];
        // A cell already used as a target cannot be a source
        if (targets.count({c.x, c.y})) continue;
        // The first group always moves, the others 1 time out of 2
        if (i > 0 && rng() % 2 == 0) continue;

        // Candidate targets: in-bounds neighbours that are not a source
        std::vector<std::pair<int, int>> dirs;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                int tx = c.x + dx, ty = c.y + dy;
                if (in_bounds(s, tx, ty) && !sources.count({tx, ty}))
                    dirs.push_back({tx, ty});
            }
        if (dirs.empty()) continue;
        std::shuffle(dirs.begin(), dirs.end(), rng);

        // Whole group, or a random part of it (possibly split in two)
        int first = c.us;
        if (c.us > 1 && rng() % 2 == 0)
            first = 1 + static_cast<int>(rng() % static_cast<unsigned>(c.us));  // 1..us
        turn.push_back(Move{c.x, c.y, first, dirs[0].first, dirs[0].second});
        targets.insert(dirs[0]);
        int rest = c.us - first;
        if (rest > 0 && dirs.size() > 1 && rng() % 2 == 0) {
            turn.push_back(Move{c.x, c.y, rest, dirs[1].first, dirs[1].second});
            targets.insert(dirs[1]);
        }
        sources.insert({c.x, c.y});
    }
    return turn;
}
