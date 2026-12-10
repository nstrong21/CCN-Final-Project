#pragma once

// Fixed workload: 20 rows x 50 separate marks. No randomness or mouse input.
constexpr int testUpdateCount = 1000;
constexpr int testIntervalMs = 20; // Target: 50 updates/second, about 20 seconds.
struct TestSegment { int x1, y1, x2, y2, red, green, blue, width; };
inline TestSegment testSegment(int index) {
    const int row = index / 50;
    const int column = index % 50;
    const int x = 40 + 18 * column;
    const int y = 60 + 28 * row;
    const int colors[4][3] = {{0, 0, 0}, {220, 30, 30}, {30, 130, 40}, {30, 60, 220}};
    const auto& color = colors[row % 4];
    return {x, y, x + 12, y + (column % 2 == 0 ? 8 : -8),
            color[0], color[1], color[2], 2 + row % 3};
}
