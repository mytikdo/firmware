#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace flipdo {
constexpr int32_t NoCycle = -2147483647;
constexpr size_t TaskCount = 6;
struct CivilTime {
  int year = 2000, month = 1, day = 1, hour = 0, minute = 0, second = 0;
  bool valid = false;
};
bool validCivil(const CivilTime& t);
int32_t dayNumber(int year, int month, int day);
CivilTime civilDay(int32_t day);
int weekday(int32_t day); // Monday = 0
enum class Repeat : uint8_t { Daily, EveryTwoDays, Weekdays };
enum class Status { Empty, ClockUnknown, NotDue, Open, Done };
struct Task {
  std::string name;
  bool enabled = false;
  Repeat repeat = Repeat::Daily;
  uint16_t startMinute = 360;
  uint8_t weekdays = 0x7f;
  int32_t firstDay = 0;
  int32_t cycle = NoCycle;
  bool done = false;
  bool earlyDone = false; // Confirmation belongs to the next, not-yet-started cycle.
};
struct Snapshot { std::array<Task, TaskCount> tasks; };
class Engine {
 public:
  Snapshot state;
  bool wouldUpdate(const CivilTime& now) const;
  bool update(const CivilTime& now);
  Status status(size_t row, const CivilTime& now) const;
  bool press(size_t row, bool longPress, const CivilTime& now);
  int32_t nextDay(size_t row, const CivilTime& now) const;
  bool configured() const;
  void demo(const CivilTime& now, bool english=false);
 private:
  int32_t cycleFor(const Task& task, const CivilTime& now) const;
};
std::vector<uint8_t> encode(const Snapshot& state);
bool decode(const std::vector<uint8_t>& bytes, Snapshot& out);

enum class ButtonEvent { None, Short, Long };
class Button {
 public:
  static constexpr uint32_t PressDebounceMs = 50;
  static constexpr uint32_t ReleaseDebounceMs = 80;
  static constexpr uint32_t LongPressMs = 2000;
  void begin(bool down, uint32_t now);
  // Only for a single verified, latched hardware wake. Time before setup
  // is unknown; a key already released is treated as a short wake gesture.
  void beginWake(bool down, uint32_t now);
  // A verified, still-held EXT1 wake key may count the elapsed awake boot
  // time. A key released before the first sample remains a short gesture.
  void beginBootWake(bool down, uint32_t now);
  // A verified, already released wake key is an event even if the pulse
  // ended before the CPU booted. Disarm until a stable release.
  ButtonEvent finishWakeShort(uint32_t now);
  ButtonEvent finishCapturedWake(bool down, uint32_t now, uint32_t duration);
  ButtonEvent sample(bool down, uint32_t now, uint32_t pressDebounceMs=PressDebounceMs);
  bool idle() const { return armed_ && !raw_ && !stable_ && !pressing_; }
  uint32_t lastDurationMs() const { return lastDurationMs_; }
 private:
  bool raw_ = false, stable_ = false, armed_ = true, pressing_ = false;
  uint32_t changedAt_ = 0, pressedAt_ = 0, lastDurationMs_ = 0;
};

// Cold boot never trusts a saved timestamp. On a verified deep-sleep wake,
// restoreMillis accepts the live RTC-backed system time, preserving its phase.
class Clock {
 public:
  // Explicit adjustments (and the first sync) change the revision. Routine
  // network synchronization of an already valid clock does not.
  void set(int64_t utcSeconds, uint64_t uptimeMs, bool routineSync = false);
  int64_t utcMillis(uint64_t uptimeMs) const;
  bool restoreMillis(int64_t utcMs,uint64_t uptimeMs);
  void invalidate() { if(valid_) ++adjustmentRevision_; valid_ = false; }
  uint32_t adjustmentRevision() const { return adjustmentRevision_; }
  bool advance(int64_t seconds, uint64_t uptimeMs);
  CivilTime local(uint64_t uptimeMs) const;
  // Current schedules use local minute resolution (Berlin UTC offset is whole minutes).
  uint32_t untilNextMinuteMs(uint64_t uptimeMs) const {
    if(!valid_ || uptimeMs<uptime_) return 60000;
    return 60000u-uint32_t((utcMillis(uptimeMs)%60000));
  }
  bool valid() const { return valid_; }
 private:
  int64_t epoch_ = 0;
  uint64_t uptime_ = 0;
  uint16_t phaseMs_ = 0;
  bool valid_ = false;
  uint32_t adjustmentRevision_ = 0;
};
bool parseUtc(const std::string& text, int64_t& result);
struct Reply { std::string text; bool changed = false; bool restart = false; };
class Session {
 public:
  Engine engine;
  Clock clock;
  bool tick(uint64_t uptimeMs) { return engine.update(clock.local(uptimeMs)); }
  Reply command(const std::string& line, uint64_t uptimeMs);
  std::string render(uint64_t uptimeMs) const;
};
constexpr const char* BerlinTZ = "CET-1CEST,M3.5.0/2,M10.5.0/3";
} // namespace flipdo
