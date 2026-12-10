#pragma once

#include <cmath>
#include <cstddef>
#include <optional>

// Who knows if this will work
struct ReplayDisplacement {
    struct Position { float x, y; };
    unsigned updateDepth = 0;
    bool committed = false;
    std::optional<Position> consumed;
    Position latest{};
    int owner = -1;
    std::size_t frame = 0;

    void reset() {
        committed = false;
        consumed.reset();
        owner = -1;
        frame = 0;
    }

    void beginUpdate() {
        ++updateDepth;
    }

    void endUpdate() {
        if (updateDepth) --updateDepth;
    }

    void commit(float x, float y, int serial, std::size_t index) {
        if (!updateDepth) return;
        if (!std::isfinite(x) || !std::isfinite(y)) {
            reset();
            return;
        }
        if (!consumed || owner != serial || index < frame) consumed = Position{x, y};
        latest.x = x;
        latest.y = y;
        owner = serial;
        frame = index;
        committed = true;
    }

    std::optional<Position> consume() {
        if (!updateDepth) return std::nullopt;
        if (!committed || !consumed) {
            return std::nullopt;
        }
        const Position delta{latest.x - consumed->x, latest.y - consumed->y};
        consumed = latest;
        if (!std::isfinite(delta.x) || !std::isfinite(delta.y)) {
            reset();
            return std::nullopt;
        }
        return delta;
    }
};
