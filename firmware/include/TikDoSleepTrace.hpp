#pragma once
#include "TikDoSleepPolicy.hpp"
#include <cstdint>
#include <type_traits>
namespace tikdo {
// Diagnostic only: this enum never authorizes or prevents sleep.
enum class DeepBlock : uint8_t {
    None, Disabled, Usb, Setup, Storage, Button, Display, Radio, Serial,
    Idle, ProductDisabled, ResumeMaintenance, BatteryNotReady, Budget,
    Schedule, SnapshotOrBoundary, RetainedRecord, ClockOrTimer, ArmRejected
};
constexpr DeepBlock initialDeepBlock(const SleepGate& g,bool product,bool resume,bool batteryReady) {
    return !g.enabled?DeepBlock::Disabled:g.usb?DeepBlock::Usb:g.portal?DeepBlock::Setup:
        g.dirty?DeepBlock::Storage:!g.buttonsIdle?DeepBlock::Button:!g.displayIdle?DeepBlock::Display:
        !g.radioIdle?DeepBlock::Radio:!g.serialIdle?DeepBlock::Serial:g.idleMs<sleepIdleMs?DeepBlock::Idle:
        !product?DeepBlock::ProductDisabled:resume?DeepBlock::ResumeMaintenance:
        !batteryReady?DeepBlock::BatteryNotReady:DeepBlock::None;
}
constexpr const char* deepBlockName(DeepBlock b) {
    switch(b) {
        case DeepBlock::None:return "none";
        case DeepBlock::Disabled:return "disabled";
        case DeepBlock::Usb:return "USB";
        case DeepBlock::Setup:return "setup";
        case DeepBlock::Storage:return "storage";
        case DeepBlock::Button:return "button";
        case DeepBlock::Display:return "display";
        case DeepBlock::Radio:return "radio";
        case DeepBlock::Serial:return "serial";
        case DeepBlock::Idle:return "idle";
        case DeepBlock::ProductDisabled:return "product-disabled-or-not-ready";
        case DeepBlock::ResumeMaintenance:return "resume-maintenance";
        case DeepBlock::BatteryNotReady:return "battery-not-ready";
        case DeepBlock::Budget:return "budget";
        case DeepBlock::Schedule:return "schedule";
        case DeepBlock::SnapshotOrBoundary:return "snapshot-or-boundary";
        case DeepBlock::RetainedRecord:return "retained-record";
        case DeepBlock::ClockOrTimer:return "clock-or-timer";
        case DeepBlock::ArmRejected:return "arm-rejected";
    }
    return "unknown";
}
enum class SleepMode : uint8_t {None, Deep, Light};
constexpr const char* sleepModeName(SleepMode m) {
    return m==SleepMode::Deep?"deep-retained":m==SleepMode::Light?"light":"none";
}
enum class GestureOrigin : uint8_t {None, AwakeOrUnattributed, DeepWake, BootFollowup, LightWake};
constexpr GestureOrigin gestureOrigin(bool wakeCapture,bool latchedDeep,bool observedLight) {
    return wakeCapture?(latchedDeep?GestureOrigin::DeepWake:GestureOrigin::BootFollowup):
        observedLight?GestureOrigin::LightWake:GestureOrigin::AwakeOrUnattributed;
}
constexpr const char* gestureOriginName(GestureOrigin o) {
    switch(o) {
        case GestureOrigin::DeepWake:return "deep-wake";
        case GestureOrigin::LightWake:return "light-wake-observed";
        case GestureOrigin::BootFollowup:return "boot-followup";
        case GestureOrigin::AwakeOrUnattributed:return "awake-or-unattributed";
        default:return "none";
    }
}
constexpr uint64_t epochSeconds(int64_t ms) {return ms>=946684800000LL?uint64_t(ms/1000):0;}
struct SleepTrace {
    uint32_t deepWakes=0,deepTask=0,deepSetup=0,deepTimer=0,deepAmbiguous=0;
    uint32_t lightWakes=0,lightGpio=0,lightTimer=0,lightOther=0,deepArmReject=0,lightReject=0;
    uint32_t lastElapsedMs=0,lastWakeCode=0,taskEvents=0,lastTaskDurationMs=0,lastTaskDeepCycle=0,lastTaskLightCount=0;
    uint64_t lastWakeEpoch=0,lastTaskEpoch=0;
    uint32_t lastTaskBootMs=0,lastTaskPreviousWakeCode=0;
    uint8_t lastTaskKey=0,lastTaskEvent=0;
    SleepMode lastMode=SleepMode::None,lastTaskPreviousMode=SleepMode::None;
    DeepBlock lastDeepBlock=DeepBlock::None,lastLightFallback=DeepBlock::None,lastTaskDeepBlock=DeepBlock::None;
    GestureOrigin lastTaskOrigin=GestureOrigin::None;
    // Deep elapsed originates in validated ProductRecord and includes
    // entry preparation and boot overhead. No new RTC clock reads.
    void noteDeep(unsigned code,uint32_t elapsed,uint64_t epoch) {
        ++deepWakes;
        if(code>=1 && code<=6)++deepTask;else if(code==7)++deepSetup;else if(code==8)++deepTimer;else ++deepAmbiguous;
        lastMode=SleepMode::Deep;lastElapsedMs=elapsed;lastWakeEpoch=epoch;lastWakeCode=code;
        lastDeepBlock=DeepBlock::None;
    }
    void noteLight(bool gpio,bool timer,uint32_t elapsed,DeepBlock reason,uint32_t code,uint64_t epoch) {
        ++lightWakes;if(gpio)++lightGpio;else if(timer)++lightTimer;else ++lightOther;
        lastMode=SleepMode::Light;lastElapsedMs=elapsed;lastWakeCode=code;lastWakeEpoch=epoch;
        lastLightFallback=reason;
    }
    void noteTask(uint8_t key,uint8_t event,GestureOrigin origin,uint32_t duration,uint32_t cycle,uint64_t epoch,uint32_t bootMs) {
        ++taskEvents;lastTaskKey=key;lastTaskEvent=event;lastTaskOrigin=origin;
        lastTaskDurationMs=duration;lastTaskDeepCycle=cycle;lastTaskLightCount=lightWakes;lastTaskEpoch=epoch;
        lastTaskBootMs=bootMs;lastTaskPreviousMode=lastMode;lastTaskPreviousWakeCode=lastWakeCode;
        lastTaskDeepBlock=lastDeepBlock;
    }
};
static_assert(std::is_trivially_copyable<SleepTrace>::value,"RTC trace must contain only values");
static_assert(sizeof(SleepTrace)<=128,"RTC trace budget");
}
