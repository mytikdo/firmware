#pragma once
#include <cmath>
#include <cstddef>

namespace flipdo {
// Prepared display policy; NOT yet wired into the ESP runtime or a battery sensor.
// Thresholds are provisional until the final display-refresh energy is measured.
enum class DisplayScreen { List, Success, Charge };
enum class DisplayAction { Ignore, Task, ReturnToList };
class DisplayState {
 public:
  explicit DisplayState(bool chargeRequired = false) : lowBattery_(chargeRequired),
    screen_(chargeRequired ? DisplayScreen::Charge : DisplayScreen::List) {}
  bool chargeRequired() const { return lowBattery_; }
  static constexpr float CriticalPercent = 5.0f;
  static constexpr float ResumePercent = 10.0f;
  DisplayScreen update(bool allDueTasksDone, float batteryPercent = -1, bool celebrate = true) {
    if (std::isfinite(batteryPercent) && batteryPercent >= 0 && batteryPercent <= 100) {
      if (batteryPercent <= CriticalPercent) lowBattery_ = true;
      else if (batteryPercent >= ResumePercent) lowBattery_ = false;
    }
    if (!allDueTasksDone) dismissed_ = false;
    screen_ = lowBattery_ ? DisplayScreen::Charge :
      allDueTasksDone && celebrate && !dismissed_ ? DisplayScreen::Success : DisplayScreen::List;
    return screen_;
  }
  // Call update with current task/battery state before dispatching a button event.
  // Only Task may be forwarded to Engine::press; all other events are consumed here.
  DisplayAction button(size_t row, bool longPress) {
    if (row >= 6 || screen_ == DisplayScreen::Charge) return DisplayAction::Ignore;
    if (screen_ == DisplayScreen::Success) {
      if (row == 5 && !longPress) {
        dismissed_ = true; screen_ = DisplayScreen::List;
        return DisplayAction::ReturnToList;
      }
      return DisplayAction::Ignore;
    }
    return DisplayAction::Task;
  }
  DisplayScreen screen() const { return screen_; }
 private:
  bool lowBattery_ = false, dismissed_ = false;
  DisplayScreen screen_ = DisplayScreen::List;
};
} // namespace flipdo
