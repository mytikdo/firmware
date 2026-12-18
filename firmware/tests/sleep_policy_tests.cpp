#include "TikDoSleepPolicy.hpp"
#include "TikDoSleepTrace.hpp"
#include "TikDoRefreshPlan.hpp"
#include "TikDoDeepProbe.hpp"
#include "TikDoButtonPolicy.hpp"
#include <FlipDoCore.hpp>
#include <cassert>
#include <iostream>
int main() {
    using namespace tikdo;
    assert(deepProbeMask()==((1ULL<<18)|(1ULL<<17)|(1ULL<<16)|(1ULL<<15)|(1ULL<<14)|(1ULL<<8)|(1ULL<<12)));
    for(unsigned i=0;i<7;++i) assert(deepProbeCode(1ULL<<deepProbePins[i],false)==i+1);
    assert(deepProbeCode(0,true)==8);
    assert(deepProbeCode(0,false)==9);
    assert(deepProbeCode((1ULL<<18)|(1ULL<<17),false)==9);
    assert(deepProbeCode(1ULL<<0,false)==9);
    assert(energyFullRefresh(false,true,false,0,5));
    assert(energyFullRefresh(true,false,false,0,5));
    assert(energyFullRefresh(true,true,true,0,5));
    assert(energyFullRefresh(true,true,false,5,5));
    assert(!energyFullRefresh(true,true,false,4,5));
    SleepGate g{true,false,false,false,true,true,true,true,5000};
    assert(sleepDuration(g,60000,60000,60000)==10000);
    assert(sleepDuration(g,4000,8000,9000)==4000);
    assert(sleepDuration(g,8000,3000,9000)==3000);
    assert(sleepDuration(g,8000,9000,2000)==2000);
    assert(sleepDuration(g,0,60000,60000)==0);
    assert(sleepDuration(g,60000,0,60000)==0);
    assert(sleepDuration(g,60000,60000,29)==0);
    assert(sleepDuration(g,60000,60000,30)==30);
    auto t=g;t.idleMs=4999;assert(!sleepDuration(t,60000,60000,60000));
    for(auto field:{&SleepGate::enabled,&SleepGate::buttonsIdle,&SleepGate::displayIdle,&SleepGate::radioIdle,&SleepGate::serialIdle}) {
        t=g;t.*field=false;assert(!sleepDuration(t,60000,60000,60000));
    }
    for(auto field:{&SleepGate::usb,&SleepGate::portal,&SleepGate::dirty}) {
        t=g;t.*field=true;assert(!sleepDuration(t,60000,60000,60000));
    }
    // R4.6.9 trace is observation only. The sleep gates remain unchanged.
    assert(initialDeepBlock(g,true,false,true)==DeepBlock::None);
    assert(initialDeepBlock(g,false,false,true)==DeepBlock::ProductDisabled);
    assert(initialDeepBlock(g,true,true,true)==DeepBlock::ResumeMaintenance);
    assert(initialDeepBlock(g,true,false,false)==DeepBlock::BatteryNotReady);
    t=g;t.usb=true;assert(initialDeepBlock(t,true,false,true)==DeepBlock::Usb);
    t=g;t.dirty=true;assert(initialDeepBlock(t,true,false,true)==DeepBlock::Storage);
    t=g;t.portal=true;assert(initialDeepBlock(t,true,false,true)==DeepBlock::Setup);
    t=g;t.buttonsIdle=false;assert(initialDeepBlock(t,true,false,true)==DeepBlock::Button);
    t=g;t.displayIdle=false;assert(initialDeepBlock(t,true,false,true)==DeepBlock::Display);
    t=g;t.radioIdle=false;assert(initialDeepBlock(t,true,false,true)==DeepBlock::Radio);
    t=g;t.serialIdle=false;assert(initialDeepBlock(t,true,false,true)==DeepBlock::Serial);
    t=g;t.idleMs=4999;assert(initialDeepBlock(t,true,false,true)==DeepBlock::Idle);
    t=g;t.enabled=false;assert(initialDeepBlock(t,true,false,true)==DeepBlock::Disabled);
    assert(gestureOrigin(true,true,false)==GestureOrigin::DeepWake);
    assert(gestureOrigin(true,false,false)==GestureOrigin::BootFollowup);
    assert(gestureOrigin(false,true,false)==GestureOrigin::AwakeOrUnattributed);
    assert(gestureOrigin(false,false,true)==GestureOrigin::LightWake);
    assert(epochSeconds(-1)==0 && epochSeconds(0)==0 && epochSeconds(1797440000123LL)==1797440000ULL);
    SleepTrace trace{};
    trace.noteDeep(1,45000,1797440000);
    trace.noteTask(1,1,GestureOrigin::DeepWake,90,1,1797440001,25);
    trace.noteDeep(8,60000,1797440060);
    trace.noteLight(true,false,3000,DeepBlock::BatteryNotReady,7,1797440063);
    trace.noteTask(2,2,GestureOrigin::LightWake,2500,2,1797440066,2800);
    trace.noteLight(false,true,10000,DeepBlock::RetainedRecord,4,1797440076);
    trace.noteDeep(9,20000,1797440096);
    trace.noteDeep(7,30000,1797440126); // Setup to read diagnostics.
    assert(trace.deepWakes==4 && trace.deepTask==1 && trace.deepTimer==1 &&
           trace.deepSetup==1 && trace.deepAmbiguous==1);
    assert(trace.lightWakes==2 && trace.lightGpio==1 && trace.lightTimer==1);
    assert(trace.lastMode==SleepMode::Deep && trace.lastWakeCode==7 && trace.lastElapsedMs==30000);
    assert(trace.lastLightFallback==DeepBlock::RetainedRecord);
    assert(trace.taskEvents==2 && trace.lastTaskKey==2 && trace.lastTaskEvent==2 &&
           trace.lastTaskOrigin==GestureOrigin::LightWake && trace.lastTaskDurationMs==2500 &&
           trace.lastTaskDeepCycle==2 && trace.lastTaskLightCount==1 && trace.lastTaskEpoch==1797440066 && trace.lastTaskBootMs==2800 &&
           trace.lastTaskPreviousMode==SleepMode::Light && trace.lastTaskPreviousWakeCode==7);
    using flipdo::Button;using flipdo::ButtonEvent;
    for(uint32_t duration:{200u,1999u,2000u,3200u}) {
        Button b;b.begin(false,0);assert(b.idle());
        // Intentional sleep gap. Wake code samples the real level without begin().
        const uint32_t wake=30000;
        assert(b.sample(true,wake)==ButtonEvent::None);assert(!b.idle());
        b.sample(true,wake+50);assert(!b.idle());
        b.sample(false,wake+duration);assert(!b.idle());
        assert(b.sample(false,wake+duration+80)==(duration>=2000?ButtonEvent::Long:ButtonEvent::Short));
        assert(b.idle());
    }
    Button b;b.begin(false,0);b.sample(true,30000);b.sample(false,30020);
    assert(b.sample(false,30100)==ButtonEvent::None && b.idle());
    b.begin(true,0);assert(!b.idle());b.sample(false,50);b.sample(false,130);assert(b.idle());
    // R2.1 boot override: releasing Setup held at startup must not open the portal.
    Button bootSetup;bootSetup.begin(true,0);assert(!bootSetup.idle());
    assert(bootSetup.sample(true,4000)==ButtonEvent::None);
    assert(bootSetup.sample(false,4100)==ButtonEvent::None);
    assert(bootSetup.sample(false,4180)==ButtonEvent::None && bootSetup.idle());
    // Once released, an ordinary subsequent long gesture is still recognized.
    assert(bootSetup.sample(true,5000)==ButtonEvent::None);
    bootSetup.sample(true,5050);bootSetup.sample(false,8200);
    assert(bootSetup.sample(false,8280)==ButtonEvent::Long);
    assert(bootSetup.lastDurationMs()>=3000);
    // Retained EXT1 wake after the press has already ended: exactly one short.
    Button wakeReleased;wakeReleased.beginWake(false,100);
    assert(wakeReleased.sample(false,179)==ButtonEvent::None);
    assert(wakeReleased.sample(false,180)==ButtonEvent::Short);
    assert(wakeReleased.sample(false,300)==ButtonEvent::None && wakeReleased.idle());
    for(uint32_t duration:{200u,1999u,2000u,2800u}) {
        Button wakeHeld;wakeHeld.beginWake(true,100);
        assert(wakeHeld.sample(true,150)==ButtonEvent::None);
        assert(wakeHeld.sample(false,100+duration)==ButtonEvent::None);
        assert(wakeHeld.sample(false,180+duration)==(duration>=2000?ButtonEvent::Long:ButtonEvent::Short));
        assert(wakeHeld.idle());
    }
    assert(setupHoldMs==3000 && serviceHoldMs==6000);
    assert(usbSleepGuard(true,false,20000,0));
    assert(usbSleepGuard(false,true,20000,0));
    assert(usbSleepGuard(false,false,14999,0));
    assert(!usbSleepGuard(false,false,15000,0));
    assert(usbSleepGuard(false,false,3,0xfffffff0u));
    flipdo::Clock c;assert(c.untilNextMinuteMs(0)==60000);
    int64_t epoch;assert(flipdo::parseUtc("2026-12-10T20:59:55Z",epoch));
    c.set(epoch,1234);assert(c.untilNextMinuteMs(1234)==5000);
    assert(c.untilNextMinuteMs(1734)==4500);assert(c.untilNextMinuteMs(6233)==1);
    assert(c.untilNextMinuteMs(6234)==60000);assert(c.local(6234).minute==0);
    std::cout<<"Sleep gating, maintenance deadlines and first short/long wake gesture tests passed\n";
}
