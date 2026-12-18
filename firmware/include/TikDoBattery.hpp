#pragma once
#include <cstdint>

namespace tikdo {
// MAX17048 register encoding. The gauge estimates SoC and its derivative,
// not current or the state of the USB charger.
constexpr bool batteryVersionValid(uint16_t raw) {
    return (raw & 0xFFF0u) == 0x0010u;
}
constexpr double batteryVoltage(uint16_t raw) { return raw * 0.000078125; }
constexpr double batteryPercent(uint16_t raw) { return raw / 256.0; }
constexpr double batteryRate(uint16_t raw) {
    return (raw < 0x8000u ? int32_t(raw) : int32_t(raw) - 65536) * 0.208;
}
constexpr uint32_t batteryPeriodMs = 60000;
constexpr uint32_t batterySparsePeriodMs = 6u * 60u * 60u * 1000u;
constexpr uint32_t batteryOpportunityMs = 60u * 60u * 1000u;
// Prototype policy only: not a battery protection/low-voltage threshold.
// Invalid or low sampled SoC keeps the original short interval.
constexpr uint32_t batterySampleIntervalMs(bool sparse, int percent) {
    return sparse && percent > 20 && percent <= 100 ? batterySparsePeriodMs : batteryPeriodMs;
}
constexpr bool batteryDue(uint32_t now, uint32_t previous, uint32_t interval=batteryPeriodMs) {
    return uint32_t(now - previous) >= interval;
}
constexpr bool batteryOpportunityDue(uint32_t now,uint32_t previous,bool sparse,int percent) {
    return sparse && percent>20 && percent<=100 && batteryDue(now,previous,batteryOpportunityMs);
}
// UI-only filtering; these bounds reject implausible samples, NOT protection thresholds.
constexpr int batteryUnknown = -1;
constexpr int batteryDisplayValue(int previous, uint16_t voltageRaw, uint16_t socRaw) {
    if (batteryVoltage(voltageRaw) < 2.5 || batteryVoltage(voltageRaw) > 4.25 || socRaw > 25600u)
        return batteryUnknown;
    const int percent = (int(socRaw) + 128) / 256;
    if (previous < 0 || percent == 0 || percent == 100 || previous == 0 || previous == 100 ||
        percent >= previous + 2 || percent <= previous - 2) return percent;
    return previous;
}
// Main-loop-owned, never called by the display worker.
int batteryDisplayPercent();
// Provisional prototype thresholds. NOT cell electrical protection limits.
constexpr int batteryWarnMv=3650, batteryCriticalMv=3500, batteryRecoveryMv=3700, batteryLastRefreshMinMv=3400;
constexpr uint32_t reservePollMs=120000;
struct BatteryHealth {
    int mv=0, percent=-1;
    uint8_t risingSamples=0;
    constexpr bool voltageValid() const {return mv>=2500 && mv<=4250;}
    constexpr bool percentValid() const {return percent>=0 && percent<=100;}
    constexpr bool warning() const {return voltageValid() && (mv<=batteryWarnMv || (percentValid() && percent<=10));}
    constexpr bool critical() const {return voltageValid() && (mv<=batteryCriticalMv || (percentValid() && percent<=5 && mv<=3700));}
    constexpr bool recovered() const {return voltageValid() && mv>=batteryRecoveryMv && percentValid() && percent>=10;}
    constexpr bool rising() const {return voltageValid() && percentValid() && percent<100 && risingSamples>=2;}
};
// CRATE is an estimated SoC derivative, not a charger-state signal. Two
// successive plausible samples and non-falling voltage reduce false positives.
constexpr BatteryHealth batteryHealth(BatteryHealth previous,uint16_t voltageRaw,uint16_t socRaw,uint16_t rateRaw,bool spaced=true) {
    BatteryHealth next{int(batteryVoltage(voltageRaw)*1000.0+0.5),batteryDisplayValue(batteryUnknown,voltageRaw,socRaw),0};
    if(next.voltageValid() && next.percentValid() && next.percent<100 && batteryRate(rateRaw)>=2.0 &&
       (!previous.voltageValid() || next.mv+10>=previous.mv))
        next.risingSamples=!spaced && previous.risingSamples?previous.risingSamples:previous.risingSamples>=2?2:uint8_t(previous.risingSamples+1);
    return next;
}
constexpr uint32_t healthIntervalMs(bool sparse,BatteryHealth h) {
    return h.mv<=3700 || h.risingSamples || h.warning() ? batteryPeriodMs : batterySampleIntervalMs(sparse,h.percent);
}
struct BatteryResume { int shown=-1, sampled=-1; uint32_t ageMs=0; BatteryHealth health{}; };
BatteryHealth batteryHealthState();
uint32_t batterySampleSequence();
// USB host presence is not charger presence. While attached, sample once/minute.
void batteryHostPresent(bool present);
void batteryReserveMode();
BatteryResume batteryResumeState();
void batteryBeginRetained(const BatteryResume& state);
bool batteryDeepReady();
bool batteryIdle();
void batteryBegin(bool gateI2cBetweenSamples=false, bool sparseSamples=false);
// Bench only, before Wire is initialized.
void batteryBenchOff();
void batteryRequest();
void batteryRequestIfStale();
void batteryLoop();
// Zero while a sample is pending/in progress. Main-loop owned.
uint32_t batterySleepBudgetMs();
}
