#pragma once
#include <cstdint>
#include <array>
#include <FlipDoCore.hpp>

namespace tikdo {
// Polling prototype only. A long gap can hide edges (ePaper, network, NVS).
// Discard the uncertain gesture instead of interpreting it as a long press.
constexpr uint32_t maxButtonSampleGapMs = 100;
// Only the six product task keys; Setup retains the conservative 50 ms.
constexpr uint32_t taskPressDebounceMs = 20;
constexpr uint32_t wakeFastCaptureMs = 10000; // includes normal 6-8 s Setup service gesture
constexpr uint32_t setupHoldMs = 3000;
// Accessible external Setup key, distinct from the ordinary portal gesture.
constexpr uint32_t serviceHoldMs = 6000;
constexpr uint32_t usbGraceMs = 15000;
constexpr bool usbSleepGuard(bool service,bool connected,uint32_t now,uint32_t lastSeen) {
    return service || connected || uint32_t(now-lastSeen)<usbGraceMs;
}
constexpr bool buttonSampleGap(uint32_t previous, uint32_t now) {
    return uint32_t(now - previous) > maxButtonSampleGapMs;
}
// Main loop services this latched hardware-wake capture before radio, portal,
// NVS and logging. Stop only when every waking key has completed its gesture.
struct WakeInputCapture {
    uint8_t mask=0, firstHeld=0, firstSample=0;
    uint8_t captured=0, capturedReleased=0, releaseSeen=0;
    std::array<uint32_t,6> captureDuration{}, releaseAt{};
    // Only the verified single task key from the wake stub. A completed
    // gesture survives initialization gaps. A proven hold still waits for
    // release, without having to measure a second two-second interval.
    void seedCaptured(flipdo::Button& b,unsigned i,bool down,uint32_t now,uint32_t duration,bool released) {
        if(i>=6)return;
        const auto bit=uint8_t(1u<<i);
        mask|=bit;captured|=bit;
        if(released)capturedReleased|=bit;
        captureDuration[i]=duration;
        b.begin(down,now);
    }
    bool pending() const {return mask!=0;}
    void seed(flipdo::Button& b,unsigned i,bool latched,bool down,uint32_t now,
              bool acceptFollowup=false) {
        if(latched) {
            const auto bit=uint8_t(1u<<i);
            mask|=bit;firstSample|=bit;
            if(down)firstHeld|=bit;
            b.beginBootWake(down,now);
        }
        else if(i<6 && down && acceptFollowup) {
            // A different task key is already LOW after a verified short
            // wake gesture. Observe it as a new press, not a held key at
            // cold boot. Never infer its unobserved pre-boot duration.
            // Unlike a latched wake, this must pass normal press debounce.
            mask|=uint8_t(1u<<i);
            b.begin(false,now);
            b.sample(true,now,taskPressDebounceMs);
        }
        else b.begin(down,now);
    }
    flipdo::ButtonEvent poll(flipdo::Button& b,unsigned i,bool down,uint32_t now) {
        const auto bit=uint8_t(1u<<i);
        if(i<6 && (captured&bit)) {
            if(!(capturedReleased&bit)) {
                if(down){releaseSeen&=uint8_t(~bit);return flipdo::ButtonEvent::None;}
                if(!(releaseSeen&bit)){releaseSeen|=bit;releaseAt[i]=now;return flipdo::ButtonEvent::None;}
                if(uint32_t(now-releaseAt[i])<flipdo::Button::ReleaseDebounceMs)return flipdo::ButtonEvent::None;
            }
            captured&=uint8_t(~bit);capturedReleased&=uint8_t(~bit);releaseSeen&=uint8_t(~bit);
            firstSample&=uint8_t(~bit);firstHeld&=uint8_t(~bit);
            return b.finishCapturedWake(down,now,captureDuration[i]);
        }
        // Release during initialization has no observed release time. Keep
        // the latched short gesture, never infer a long press from boot delay.
        if(firstSample&bit) {
            firstSample&=uint8_t(~bit);
            if(i<6 && !down) {
                firstHeld&=uint8_t(~bit);
                // The RTC latch is the press evidence; do not make a short
                // wake wait for a second debounced event after boot.
                return b.finishWakeShort(now);
            }
        }
        if(firstHeld&bit) {
            firstHeld&=uint8_t(~bit);
            if(!down)b.beginWake(false,now);
        }
        const auto event=b.sample(down,now,i<6?taskPressDebounceMs:flipdo::Button::PressDebounceMs);
        if(b.idle())mask&=uint8_t(~bit);
        return event;
    }
};
}
