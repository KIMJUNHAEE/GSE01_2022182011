#include "stdafx.h"
#include "NavigationGrid.h"
#include <algorithm>
#include <cmath>
#include <queue>
#include <stdexcept>

namespace
{
    constexpr int DX[] = {1, -1, 0, 0};
    constexpr int DY[] = {0, 0, 1, -1};

    float Distance(Vec2 a, Vec2 b)
    {
        Vec2 d = a - b;
        return std::sqrt(d.x * d.x + d.y * d.y);
    }
} // namespace

NavigationGrid::NavigationGrid(Vec2 origin, int width, int height, float step)
    : origin(origin), width(width), height(height), step(step)
{
    if (width <= 0 || height <= 0 || step <= 0 || width > 4096 || height > 4096)
    {
        throw std::invalid_argument("Invalid navigation grid dimensions");
    }
    open.resize(width * height);
    edges.resize(width * height);
    flow.resize(width * height, -1);
}

Vec2 NavigationGrid::Position(int index) const
{
    return origin + Vec2{(index % width) * step, (index / width) * step};
}

bool NavigationGrid::IsOpen(int index) const
{
    return index >= 0 && index < Count() && open[index] != 0;
}

int NavigationGrid::Count() const
{
    return width * height;
}

int NavigationGrid::Neighbor(int index, int direction) const
{
    int x = index % width + DX[direction], y = index / width + DY[direction];
    return x < 0 || y < 0 || x >= width || y >= height ? -1 : y * width + x;
}

void NavigationGrid::Rebuild(const WalkTest& walk)
{
    std::fill(edges.begin(), edges.end(), 0);
    std::fill(flow.begin(), flow.end(), -1);
    source = -1;
    for (int i = 0; i < Count(); ++i)
    {
        open[i] = walk(Position(i), .28f);
    }
    for (int i = 0; i < Count(); ++i)
    {
        if (!IsOpen(i))
        {
            continue;
        }
        for (int d = 0; d < 4; ++d)
        {
            int next = Neighbor(i, d);
            if (!IsOpen(next))
            {
                continue;
            }
            bool clear = true;
            int steps = (std::max)(1, (int)std::ceil(step / .12f));
            for (int n = 1; n < steps && clear; ++n)
            {
                clear =
                    walk(Position(i) + (Position(next) - Position(i)) * ((float)n / steps), .28f);
            }
            if (clear)
            {
                edges[i] |= (1 << d);
            }
        }
    }
}

int NavigationGrid::Nearest(Vec2 position, const PathTest& path) const
{
    // The closest open node with a clear path. Candidates are tested nearest-first, so the
    // (expensive) path test usually runs once instead of for every cell in the 5x5 window.
    int cx = (int)std::round((position.x - origin.x) / step);
    int cy = (int)std::round((position.y - origin.y) / step);
    std::pair<float, int> candidates[25];
    int count = 0;
    for (int y = (std::max)(0, cy - 2); y <= (std::min)(height - 1, cy + 2); ++y)
    {
        for (int x = (std::max)(0, cx - 2); x <= (std::min)(width - 1, cx + 2); ++x)
        {
            const int i = y * width + x;
            if (IsOpen(i))
            {
                candidates[count++] = {Distance(position, Position(i)), i};
            }
        }
    }
    std::sort(candidates, candidates + count);
    for (int i = 0; i < count; ++i)
    {
        if (path(position, Position(candidates[i].second), .22f))
        {
            return candidates[i].second;
        }
    }
    return -1;
}

bool NavigationGrid::Connected(Vec2 start, const PathTest& path) const
{
    int first = Nearest(start, path);
    if (first < 0)
    {
        return false;
    }
    std::vector<bool> visited(Count(), false);
    std::queue<int> pending;
    pending.push(first);
    visited[first] = true;
    while (!pending.empty())
    {
        int current = pending.front();
        pending.pop();
        for (int d = 0; d < 4; ++d)
        {
            int next = Neighbor(current, d);
            if ((edges[current] & (1 << d)) && !visited[next])
            {
                visited[next] = true;
                pending.push(next);
            }
        }
    }
    for (int i = 0; i < Count(); ++i)
    {
        if (IsOpen(i) && !visited[i])
        {
            return false;
        }
    }
    return true;
}

void NavigationGrid::BuildFlow(Vec2 target, const PathTest& path)
{
    int first = Nearest(target, path);
    if (first == source)
    {
        return;
    }
    source = first;
    std::fill(flow.begin(), flow.end(), -1);
    if (first < 0)
    {
        return;
    }
    std::queue<int> pending;
    pending.push(first);
    flow[first] = 0;
    while (!pending.empty())
    {
        int current = pending.front();
        pending.pop();
        for (int d = 0; d < 4; ++d)
        {
            int next = Neighbor(current, d);
            if ((edges[current] & (1 << d)) && flow[next] < 0)
            {
                flow[next] = flow[current] + 1;
                pending.push(next);
            }
        }
    }
}

Vec2 NavigationGrid::NextTarget(Vec2 position, Vec2 target, const PathTest& path,
                                bool tryDirect) const
{
    if (tryDirect && path(position, target, .22f))
    {
        return target;
    }
    int current = Nearest(position, path);
    if (current < 0 || flow[current] < 0)
    {
        return position;
    }
    int best = current;
    for (int d = 0; d < 4; ++d)
    {
        int next = Neighbor(current, d);
        if ((edges[current] & (1 << d)) && flow[next] >= 0 && flow[next] < flow[best] &&
            path(position, Position(next), .22f))
        {
            best = next;
        }
    }
    return Position(best);
}

std::vector<Vec2> NavigationGrid::FindPath(Vec2 from, Vec2 to, const PathTest& path) const
{
    if (path(from, to, .28f))
    {
        return {to};
    }
    int start = Nearest(from, path), end = Nearest(to, path);
    if (start < 0 || end < 0)
    {
        return {};
    }
    auto heuristic = [&](int index)
    {
        return std::abs(index % width - end % width) + std::abs(index / width - end / width);
    };
    using Entry = std::pair<int, int>;
    std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> pending;
    std::vector<int> cost(Count(), -1), parent(Count(), -1);
    cost[start] = 0;
    pending.push({heuristic(start), start});
    while (!pending.empty())
    {
        auto entry = pending.top();
        pending.pop();
        int current = entry.second;
        if (entry.first != cost[current] + heuristic(current))
        {
            continue;
        }
        if (current == end)
        {
            break;
        }
        for (int d = 0; d < 4; ++d)
        {
            int next = Neighbor(current, d);
            if ((edges[current] & (1 << d)) && (cost[next] < 0 || cost[next] > cost[current] + 1))
            {
                cost[next] = cost[current] + 1;
                parent[next] = current;
                pending.push({cost[next] + heuristic(next), next});
            }
        }
    }
    if (cost[end] < 0)
    {
        return {};
    }
    std::vector<Vec2> reverse;
    for (int current = end; current != start; current = parent[current])
    {
        reverse.push_back(Position(current));
    }
    reverse.push_back(Position(start));
    std::reverse(reverse.begin(), reverse.end());
    reverse.push_back(to);
    // Keep corners, not one waypoint per grid node. Every shortened segment is collision-tested.
    std::vector<Vec2> result;
    Vec2 previous = from;
    for (size_t i = 0; i < reverse.size();)
    {
        size_t last = i;
        while (last + 1 < reverse.size() && path(previous, reverse[last + 1], .28f))
        {
            ++last;
        }
        result.push_back(reverse[last]);
        previous = reverse[last];
        i = last + 1;
    }
    return result;
}
