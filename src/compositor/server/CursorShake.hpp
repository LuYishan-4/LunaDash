#pragma once

#include <chrono>
#include <deque>

namespace LunaDash {

// Finds the pointer in a shake (much travel in a small area) and grows the
// cursor while it lasts, on a spring back to its size after.
class CursorShake {
public:
  using Clock = std::chrono::steady_clock;

  // The pointer is at (x, y); true when that shook it.
  bool moved(double x, double y, Clock::time_point now);
  // Steps the growth to `now`; false once it rests at 1.
  bool advance(Clock::time_point now);
  // How many times larger the cursor is drawn.
  double growth() const { return growth_; }

private:
  struct Sample {
    Clock::time_point time;
    double x = 0;
    double y = 0;
  };

  // Turning points of the pointer's path in the last moments.
  std::deque<Sample> strokes_;
  Clock::time_point lastShake_{};
  Clock::time_point lastStep_{};
  double growth_ = 1.0;
  double speed_ = 0.0;
  double target_ = 1.0;
};

} // namespace LunaDash
