#pragma once
#include <cstdint>
#include <algorithm>
namespace tikdo {
constexpr uint32_t sleepIdleMs=5000;
constexpr uint32_t sleepMaxMs=10000; // R2 bounded maintenance/USB recovery poll
constexpr uint32_t sleepMinMs=30;
struct SleepGate {
    bool enabled=false, usb=false, portal=false, dirty=false;
    bool buttonsIdle=false, displayIdle=false, radioIdle=false, serialIdle=false;
    uint32_t idleMs=0;
};
constexpr uint32_t sleepDuration(const SleepGate& g,uint32_t batteryMs,uint32_t networkMs,uint32_t clockMs) {
    if(!g.enabled || g.usb || g.portal || g.dirty || !g.buttonsIdle || !g.displayIdle || !g.radioIdle || !g.serialIdle || g.idleMs<sleepIdleMs) return 0;
    const auto ms=std::min({sleepMaxMs,batteryMs,networkMs,clockMs});
    return ms>=sleepMinMs?ms:0;
}
}
