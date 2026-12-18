#include "TikDoBattery.hpp"
#include <Arduino.h>
#include <Wire.h>

namespace tikdo {
namespace {
constexpr uint8_t address = 0x36;
constexpr uint8_t registers[] = {0x08, 0x02, 0x04, 0x16};
constexpr const char* names[] = {"VERSION", "VCELL", "SOC", "CRATE"};
uint16_t values[4]{};
int displayPercent = batteryUnknown;
int lastSamplePercent = batteryUnknown;
bool ready = false, requested = false, active = false;
bool gateI2c = false, busPowered = false, sparse = false;
uint8_t step = 0;
uint32_t last = 0, powerOn = 0, sequence=0;
BatteryHealth health{};
bool hostPresent=false;
uint32_t sampleInterval() {return hostPresent?batteryPeriodMs:healthIntervalMs(sparse,health);}
void invalidSample(){displayPercent=lastSamplePercent=batteryUnknown;health={};}

bool readRegister(uint8_t reg, uint16_t& value) {
    Wire.beginTransmission(address);
    if (Wire.write(reg) != 1) { Wire.endTransmission(true); return false; }
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(address, size_t(2), true) != 2 || Wire.available() != 2) {
        while (Wire.available()) Wire.read();
        return false;
    }
    const int high = Wire.read(), low = Wire.read();
    if (high < 0 || low < 0) return false;
    value = uint16_t((uint16_t(high) << 8) | uint16_t(low));
    return true;
}
void finish() {
    if(gateI2c) {
        // Release I2C before removing the switched pull-up/port supply.
        // If the driver cannot release the bus, leave it powered rather than
        // remove pull-ups under a potentially active I2C peripheral.
        if(!ready || Wire.end()) {
            ready=false;
            pinMode(SDA,INPUT); pinMode(SCL,INPUT);
            digitalWrite(PIN_I2C_POWER,LOW); busPowered=false;
            if(Serial)Serial.println("[BAT] I2C power OFF between samples");
        } else {
            if(Serial)Serial.println("[BAT] I2C release failed; bus kept powered");
        }
    }
    active = false;
    last = millis();++sequence;
}
}
void batteryBenchOff() {
    pinMode(SDA,INPUT); pinMode(SCL,INPUT);
    pinMode(PIN_I2C_POWER,OUTPUT); digitalWrite(PIN_I2C_POWER,LOW);
}
void batteryBegin(bool gateI2cBetweenSamples, bool sparseSamples) {
    gateI2c=gateI2cBetweenSamples;
    sparse=sparseSamples;
    pinMode(PIN_I2C_POWER, OUTPUT);
    digitalWrite(PIN_I2C_POWER, HIGH);
    busPowered=true;
    powerOn = millis();
    requested = true;
}
BatteryResume batteryResumeState() {
    return {displayPercent,lastSamplePercent,uint32_t(millis()-last),health};
}
void batteryBeginRetained(const BatteryResume& state) {
    gateI2c=true;sparse=true;ready=false;active=false;requested=false;busPowered=false;
    batteryBenchOff();
    displayPercent=state.shown;lastSamplePercent=state.sampled;health=state.health;
    last=millis()-(state.ageMs>batterySparsePeriodMs?batterySparsePeriodMs:state.ageMs);
}
bool batteryIdle(){return !active && !requested;}
bool batteryDeepReady() {return !busPowered && batteryIdle();}
int batteryDisplayPercent() { return displayPercent; }
BatteryHealth batteryHealthState(){return health;}
uint32_t batterySampleSequence(){return sequence;}
void batteryHostPresent(bool present){if(present && !hostPresent)requested=true;hostPresent=present;}
void batteryReserveMode(){gateI2c=true;sparse=false;requested=true;}
void batteryRequest() { requested = true; }
void batteryRequestIfStale() {
    if(!active && !requested && batteryOpportunityDue(millis(),last,sparse,lastSamplePercent))
        requested=true;
}
uint32_t batterySleepBudgetMs() {
    if(active || requested) return 0;
    const uint32_t elapsed=uint32_t(millis()-last);
    const auto interval=sampleInterval();
    return elapsed>=interval?0:interval-elapsed;
}
void batteryLoop() {
    const uint32_t now = millis();
    if (!active) {
        if (!requested && !batteryDue(now, last, sampleInterval())) return;
        if(!busPowered) {
            digitalWrite(PIN_I2C_POWER,HIGH); busPowered=true; powerOn=now;
            requested=true; // block sleep throughout the 20 ms settling phase
            return;
        }
        if(uint32_t(now-powerOn)<20) return;
        requested = false;
        if (!ready) {
            ready = Wire.begin(SDA, SCL, 100000);
            Wire.setTimeOut(10);
            if (!ready) { Serial.println("[BAT] I2C init failed; no reading"); invalidSample(); finish(); return; }
        }
        active = true;
        step = 0;
    }
    // One register per pass, no wait for conversion, no writes to gauge settings.
    if (!readRegister(registers[step], values[step])) {
        Serial.printf("[BAT] %s read failed; no reading\n", names[step]);
        invalidSample();
        finish(); return;
    }
    if (step == 0 && !batteryVersionValid(values[0])) {
        Serial.printf("[BAT] VERSION 0x%04X invalid; no reading\n", unsigned(values[0]));
        invalidSample();
        finish(); return;
    }
    if (++step < 4) return;
    // Report raw estimates, including out-of-range values for diagnostics.
    const double voltage = batteryVoltage(values[1]);
    const double soc = batteryPercent(values[2]);
    const double rate = batteryRate(values[3]);
    displayPercent = batteryDisplayValue(displayPercent, values[1], values[2]);
    lastSamplePercent = batteryDisplayValue(batteryUnknown, values[1], values[2]);
    health=batteryHealth(health,values[1],values[2],values[3],uint32_t(millis()-last)>=30000u);
    if(Serial)Serial.printf("[BAT] policy mv=%d | warning=%d critical=%d rising estimate=%d\n",health.mv,int(health.warning()),int(health.critical()),int(health.rising()));
    if(Serial)Serial.printf("[BAT] MAX17048 version=0x%04X | %.3f V | SoC %.1f %% | rate %+.2f %%/h\n",
                  unsigned(values[0]), voltage, soc, rate);
    if (voltage < 2.5 || voltage > 4.25 || soc > 100.0)
        Serial.println("[BAT] Implausible/unusual reading: verify battery and voltage; not a protection threshold");
    finish();
}
}
