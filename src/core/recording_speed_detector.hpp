#pragma once

#include <chrono>
#include <cmath>

namespace attemptplayback {

class RecordingSpeedDetector {
public:
    using Clock = std::chrono::steady_clock;

    void reset() { *this = RecordingSpeedDetector{}; }

    bool observe(int serial, double gameTime, Clock::time_point now) {
        if (serial <= 0 || !std::isfinite(gameTime) || gameTime < 0.0) {
            reset();
            return false;
        }
        if (serial != m_serial) {
            anchor(serial, gameTime, now);
            return false;
        }

        const double real = std::chrono::duration<double>(now - m_wall).count();
        const double game = gameTime - m_gameTime;
        m_wall = now;
        m_gameTime = gameTime;

        if (!(real > 0.0) || real > 0.15 || !std::isfinite(game) || game < 0.0) {
            anchor(serial, gameTime, now);
            return false;
        }

        m_wallSum += real;
        m_gameSum += game;
        ++m_samples;
        if (m_wallSum < 0.5 || m_samples < 12) return false;

        int direction = 0;
        if (m_gameSum > 0.0) {
            const double ratio = m_gameSum / m_wallSum;
            if (ratio > 1.08) direction = 1;
            else if (ratio < 0.92) direction = -1;
        }

        // Need two sus frames
        const bool detected = direction != 0 && direction == m_previousDirection;
        m_previousDirection = direction;
        m_wallSum = m_gameSum = 0.0;
        m_samples = 0;
        return detected;
    }

private:
    void anchor(int serial, double gameTime, Clock::time_point now) {
        reset();
        m_serial = serial;
        m_gameTime = gameTime;
        m_wall = now;
    }

    int m_serial = -1;
    Clock::time_point m_wall{};
    double m_gameTime = 0.0;
    double m_wallSum = 0.0;
    double m_gameSum = 0.0;
    unsigned m_samples = 0;
    int m_previousDirection = 0;
};

}