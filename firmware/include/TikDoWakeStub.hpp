#pragma once
#include <cstdint>
#include "TikDoDeepProbe.hpp"

namespace tikdo {
// GPIO0..21 and RTC IO numbers are identical on the Feather's ESP32-S3.
constexpr uint32_t taskWakePins=uint32_t(deepProbeMask()) & ~(1u<<12);
constexpr bool singleTaskWake(uint32_t mask) {
    return mask && !(mask & (mask-1u)) && !(mask & ~taskWakePins);
}
struct EarlyWake {
    uint32_t ran=0, cause=0, raw=0, live=0, key=0, duration=0, result=0, cpuMHz=0, feedRounds=0;
};
// result: 0=unmeasured, 1=stable short release, 2=stable long release,
// 3=long threshold observed while still held. Only known task keys qualify.
constexpr bool validEarlyTask(const EarlyWake& w,uint64_t sdkMask) {
    return w.ran && (w.cause & 2u) && singleTaskWake(w.key) &&
        (!sdkMask || sdkMask==w.key) &&
        ((w.raw==w.key) || (!w.raw && w.live==w.key));
}
constexpr uint64_t earlyWakeMask(const EarlyWake& w,uint64_t sdkMask) {
    return validEarlyTask(w,sdkMask)?w.key:sdkMask;
}
constexpr bool measuredEarlyTask(const EarlyWake& w,uint64_t sdkMask) {
    return validEarlyTask(w,sdkMask) && w.result>=1 && w.result<=3 &&
        ((w.result==1 && w.duration<2000) || (w.result>=2 && w.duration>=2000));
}
void armProductWakeStub(bool product);
EarlyWake consumeProductWakeStub();
}
