#include <cassert>
#include <iostream>
#include <FlipDoCore.hpp>
#include "TikDoButtonPolicy.hpp"
#include "TikDoWakeStub.hpp"
#define ARDUINO_ADAFRUIT_FEATHER_ESP32S3 1
#include "board_config.h"

int main() {
    using flipdo::Button;
    using flipdo::ButtonEvent;
    static_assert(kButtonPins[0]==18 && kButtonPins[1]==17 && kButtonPins[2]==16 &&
                  kButtonPins[3]==15 && kButtonPins[4]==14 && kButtonPins[5]==8 && kSetupPin==12);
    static_assert(!tikdo::buttonSampleGap(0,100));
    static_assert(tikdo::buttonSampleGap(0,101));
    static_assert(!tikdo::buttonSampleGap(0xfffffff0u,20));
    static_assert(tikdo::buttonSampleGap(0xfffffff0u,100));
    std::array<Button,7> buttons;
    for(auto& b:buttons)b.begin(false,0);
    for(size_t selected=0;selected<buttons.size();++selected) {
        for(size_t i=0;i<buttons.size();++i) {
            auto& b=buttons[i];
            b.begin(false,0);
            assert(b.sample(i==selected,100)==ButtonEvent::None);
            assert(b.sample(i==selected,150)==ButtonEvent::None);
            assert(b.sample(false,400)==ButtonEvent::None);
            assert(b.sample(false,480)==(i==selected?ButtonEvent::Short:ButtonEvent::None));
        }
    }
    Button b;b.begin(false,0);
    b.sample(true,100);b.sample(true,150);
    // A refresh hid edges; rearm while held instead of generating long undo.
    assert(tikdo::buttonSampleGap(150,3000));b.begin(true,3000);
    b.sample(false,3100);assert(b.sample(false,3180)==ButtonEvent::None);
    b.sample(true,3200);b.sample(true,3250);b.sample(false,3500);
    assert(b.sample(false,3580)==ButtonEvent::Short);
    // Setup uses the same debouncing but only opens after >= 3000 ms.
    for(uint32_t duration:{2999u,3000u,3500u}) {
        b.begin(false,0);b.sample(true,100);b.sample(true,150);
        b.sample(false,100+duration);
        assert(b.sample(false,180+duration)==ButtonEvent::Long);
        assert((b.lastDurationMs()>=tikdo::setupHoldMs)==(duration>=3000));
    }
    // Product wake: real boot delay is included only for a latched key
    // observed down. Isolated early polls complete the gesture before slow
    // main-loop maintenance, rather than rearming the held button.
    for(unsigned key=0;key<7;++key) {
        for(auto duration:{300u,1999u,2000u,3000u,8000u}) {
            tikdo::WakeInputCapture capture;
            b.begin(false,0);
            capture.seed(b,key,true,true,180);
            assert(capture.pending());
            for(uint32_t now=250;now<duration;now+=5)
                assert(capture.poll(b,key,true,now)==ButtonEvent::None);
            assert(capture.poll(b,key,false,duration)==ButtonEvent::None);
            assert(capture.pending());
            assert(capture.poll(b,key,false,duration+79)==ButtonEvent::None);
            assert(capture.poll(b,key,false,duration+80)==(duration>=2000?ButtonEvent::Long:ButtonEvent::Short));
            assert(b.lastDurationMs()==duration);
            assert(!capture.pending());
            assert(capture.poll(b,key,false,duration+100)==ButtonEvent::None);
        }
    }
    // All six task keys: RTC-identified tap that ended during boot is
    // delivered once on the very first poll, even if it is only 1 ms after
    // seeding. Duration is unknown; no inference of long from boot time.
    for(unsigned key=0;key<6;++key) for(bool heldAtSeed:{false,true}) {
        tikdo::WakeInputCapture capture;
        capture.seed(b,key,true,heldAtSeed,120);
        assert(capture.poll(b,key,false,121)==ButtonEvent::Short);
        assert(b.lastDurationMs()==0 && capture.pending());
        // Bounce during the stable-release guard cannot emit a second event.
        assert(capture.poll(b,key,true,125)==ButtonEvent::None);
        assert(capture.poll(b,key,false,130)==ButtonEvent::None);
        assert(capture.poll(b,key,false,209)==ButtonEvent::None);
        assert(capture.poll(b,key,false,210)==ButtonEvent::None);
        assert(!capture.pending());
        assert(capture.poll(b,key,false,500)==ButtonEvent::None);
        // Next deliberate tap gets through with 20 ms, not 50 ms.
        assert(capture.poll(b,key,true,510)==ButtonEvent::None);
        assert(capture.poll(b,key,true,530)==ButtonEvent::None);
        assert(capture.poll(b,key,false,535)==ButtonEvent::None);
        assert(capture.poll(b,key,false,615)==ButtonEvent::Short);
        assert(b.lastDurationMs()==25);
    }
    // A release hidden by a long boot cannot become a false long press.
    {
        tikdo::WakeInputCapture capture;
        capture.seed(b,0,true,true,120);
        assert(capture.poll(b,0,false,3000)==ButtonEvent::Short);
        assert(capture.poll(b,0,false,3080)==ButtonEvent::None);
        assert(!capture.pending());
    }
    // Setup policy unchanged, even for an already released hardware wake.
    {
        tikdo::WakeInputCapture capture;
        capture.seed(b,6,true,false,120);
        assert(capture.poll(b,6,false,121)==ButtonEvent::None);
        assert(capture.poll(b,6,false,200)==ButtonEvent::Short);
        assert(!capture.pending());
        assert(capture.poll(b,6,true,300)==ButtonEvent::None);
        assert(capture.poll(b,6,true,320)==ButtonEvent::None);
        assert(capture.poll(b,6,false,325)==ButtonEvent::None);
        assert(capture.poll(b,6,false,405)==ButtonEvent::None);
    }
    // A normal task spike below the new threshold still does not count.
    {
        b.begin(false,0);
        assert(b.sample(true,100,tikdo::taskPressDebounceMs)==ButtonEvent::None);
        assert(b.sample(true,119,tikdo::taskPressDebounceMs)==ButtonEvent::None);
        assert(b.sample(false,119,tikdo::taskPressDebounceMs)==ButtonEvent::None);
        assert(b.sample(false,199,tikdo::taskPressDebounceMs)==ButtonEvent::None);
    }
    // Non-waking held input must still be disarmed until released.
    {
        tikdo::WakeInputCapture capture;
        capture.seed(b,0,false,true,120);
        assert(!capture.pending());
        assert(capture.poll(b,0,false,3000)==ButtonEvent::None);
        assert(capture.poll(b,0,false,3080)==ButtonEvent::None);
    }
    // Multiple latched keys: independent release events and capture lifetimes.
    {
        Button second; tikdo::WakeInputCapture capture;
        capture.seed(b,0,true,true,100);
        capture.seed(second,1,true,true,100);
        capture.poll(b,0,true,200);capture.poll(second,1,true,200);
        capture.poll(b,0,false,300);
        assert(capture.poll(b,0,false,380)==ButtonEvent::Short && capture.pending());
        for(uint32_t now=385;now<2500;now+=5)capture.poll(second,1,true,now);
        capture.poll(second,1,false,2500);
        assert(capture.poll(second,1,false,2580)==ButtonEvent::Long && !capture.pending());
    }
    // R4.6.6: a second physical key 250/500 ms after the waking gesture
    // must not be suppressed by WakeInputCapture's release guard.
    // Model uninterrupted 5 ms application polling (not USB/flash timing).
    for(uint32_t offset:{250u,500u}) {
        for(unsigned first=0;first<6;++first)for(unsigned second=0;second<6;++second) {
            if(first==second)continue;
            std::array<Button,6> keys;
            tikdo::WakeInputCapture c;
            for(unsigned i=0;i<6;++i) {
                if(i==first)c.seedCaptured(keys[i],i,false,100,60,true);
                else c.seed(keys[i],i,false,false,100);
            }
            unsigned count=0,mask=0;
            for(uint32_t now=105;now<=1000;now+=5) {
                for(unsigned i=0;i<6;++i) {
                    const bool down=i==second && now>=100+offset && now<180+offset;
                    const auto e=c.poll(keys[i],i,down,now);
                    if(e!=ButtonEvent::None) {
                        assert(e==ButtonEvent::Short);
                        ++count;mask|=1u<<i;
                    }
                }
            }
            assert(count==2 && mask==((1u<<first)|(1u<<second)) && !c.pending());
        }
    }
    // R4.6.7: a different key pressed during the boot transition
    // remains LOW at seeding (hardware seedDown=0x02). A proven short
    // wake authorizes a new, normally debounced follow-up press.
    for(unsigned first=0;first<6;++first)for(unsigned second=0;second<6;++second) {
        if(first==second)continue;
        for(uint32_t duration:{10u,25u,500u,1999u,2000u,2500u}) {
            std::array<Button,6> keys;
            tikdo::WakeInputCapture c;
            constexpr uint32_t seed=100;
            for(unsigned i=0;i<6;++i) {
                if(i==first)c.seedCaptured(keys[i],i,false,seed,77,true);
                else c.seed(keys[i],i,false,i==second,seed,true);
            }
            unsigned firstCount=0,secondCount=0;
            for(uint32_t now=seed+1;now<=seed+duration+100;++now) {
                for(unsigned i=0;i<6;++i) {
                    const bool down=i==second && now<seed+duration;
                    const auto e=c.poll(keys[i],i,down,now);
                    if(e==ButtonEvent::None)continue;
                    if(i==first) {
                        ++firstCount;assert(e==ButtonEvent::Short);
                        assert(keys[i].lastDurationMs()==77);
                    } else {
                        assert(i==second);++secondCount;
                        assert(e==(duration>=2000?ButtonEvent::Long:ButtonEvent::Short));
                        assert(keys[i].lastDurationMs()==duration);
                    }
                }
            }
            assert(firstCount==1 && secondCount==(duration>=25?1u:0u));
            assert(!c.pending());
        }
    }
    // A held Setup key never becomes a follow-up, even if enabled by caller.
    {
        tikdo::WakeInputCapture c;
        c.seed(b,6,false,true,100,true);
        assert(!c.pending());
        assert(c.poll(b,6,true,3000)==ButtonEvent::None);
        assert(c.poll(b,6,false,3100)==ButtonEvent::None);
        assert(c.poll(b,6,false,3180)==ButtonEvent::None);
    }
    // Wake-stub identification: never guess a task on empty, mixed,
    // Setup-only or conflicting hardware evidence. RTC latch is preferred.
    for(unsigned key=0;key<6;++key) {
        const uint32_t bit=1u<<kButtonPins[key];
        tikdo::EarlyWake w{1,2,bit,0,bit,0,0,40};
        assert(tikdo::earlyWakeMask(w,0)==bit);
        assert(tikdo::earlyWakeMask(w,bit)==bit);
        assert(!tikdo::measuredEarlyTask(w,0));
        w.raw=0;w.live=bit;w.duration=15;w.result=1;
        assert(tikdo::measuredEarlyTask(w,0));
        assert(tikdo::earlyWakeMask(w,0)==bit);
        assert(!tikdo::measuredEarlyTask(w,1u<<12));
        assert(tikdo::earlyWakeMask(w,1u<<12)==(1u<<12));
        w.live=0;assert(!tikdo::measuredEarlyTask(w,0));
        w.live=bit|(1u<<12);assert(!tikdo::measuredEarlyTask(w,0));
        w.live=bit;w.cause=8;assert(!tikdo::measuredEarlyTask(w,0));
        w.cause=2;w.ran=0;assert(!tikdo::measuredEarlyTask(w,0));
        w.ran=1;w.raw=bit;w.live=bit;w.result=2;w.duration=1999;
        assert(!tikdo::measuredEarlyTask(w,0));
        w.duration=2000;assert(tikdo::measuredEarlyTask(w,0));
        // Both short and long measured in the stub survive even a long
        // application boot; exactly one event, no accidental second press.
        for(uint32_t duration:{15u,1999u,2000u,2090u}) {
            tikdo::WakeInputCapture c;
            c.seedCaptured(b,key,false,3000,duration,true);
            b.begin(false,3500); // application gap/reset must not erase the capture
            assert(c.poll(b,key,false,3500)==(duration>=2000?ButtonEvent::Long:ButtonEvent::Short));
            assert(b.lastDurationMs()==duration);
            assert(c.poll(b,key,true,3505)==ButtonEvent::None);
            assert(c.poll(b,key,false,3510)==ButtonEvent::None);
            assert(c.poll(b,key,false,3590)==ButtonEvent::None && !c.pending());
            assert(c.poll(b,key,false,3800)==ButtonEvent::None);
        }
        // Stub observed two seconds before boot. No action while held;
        // a release during or after boot is long, never short or another hold.
        for(bool downAtSeed:{false,true}) {
            tikdo::WakeInputCapture c;
            c.seedCaptured(b,key,downAtSeed,3000,2000,false);
            if(downAtSeed)assert(c.poll(b,key,true,3010)==ButtonEvent::None);
            assert(c.poll(b,key,false,3020)==ButtonEvent::None);
            assert(c.poll(b,key,true,3025)==ButtonEvent::None); // release bounce
            assert(c.poll(b,key,false,3030)==ButtonEvent::None);
            b.begin(false,3150);
            assert(c.poll(b,key,false,3150)==ButtonEvent::Long);
            assert(b.lastDurationMs()==2000);
            assert(c.poll(b,key,false,3230)==ButtonEvent::None && !c.pending());
        }
    }
    static_assert(!tikdo::singleTaskWake(0));
    static_assert(!tikdo::singleTaskWake(1u<<12));
    static_assert(!tikdo::singleTaskWake((1u<<18)|(1u<<17)));
    std::cout << "Feather pin map, 7 isolated inputs, setup threshold and polling-gap policy passed\n";
}
