#include "TikDoBattery.hpp"
#include <cassert>
#include <cmath>
#include <iostream>
int main() {
    using namespace tikdo;
    assert(batteryVersionValid(0x0011));
    assert(!batteryVersionValid(0xffff));
    assert(!batteryVersionValid(0));
    assert(std::abs(batteryVoltage(53760) - 4.2) < 1e-9);
    assert(std::abs(batteryVoltage(47360) - 3.7) < 1e-9);
    assert(batteryPercent(0) == 0);
    assert(batteryPercent(0x5280) == 82.5);
    assert(batteryPercent(0x6400) == 100);
    assert(std::abs(batteryRate(10) - 2.08) < 1e-9);
    assert(std::abs(batteryRate(0xfff6) + 2.08) < 1e-9);
    assert(batteryRate(0) == 0);
    assert(!batteryDue(59999, 0));
    assert(batteryDue(60000, 0));
    assert(batteryDue(59999, 0xffffffffu));
    assert(batterySampleIntervalMs(true, 21)==21600000);
    assert(batterySampleIntervalMs(true, 100)==21600000);
    assert(batterySampleIntervalMs(true, 20)==60000);
    assert(batterySampleIntervalMs(true, -1)==60000);
    assert(batterySampleIntervalMs(true, 101)==60000);
    assert(batterySampleIntervalMs(false, 80)==60000);
    assert(!batteryDue(21599999,0,21600000));
    assert(batteryDue(21600000,0,21600000));
    assert(batteryDue(21599999,0xffffffffu,21600000));
    assert(!batteryOpportunityDue(3599999,0,true,80));
    assert(batteryOpportunityDue(3600000,0,true,80));
    assert(batteryOpportunityDue(3599999,0xffffffffu,true,80));
    assert(!batteryOpportunityDue(3600000,0,true,20));
    assert(!batteryOpportunityDue(3600000,0,true,-1));
    assert(!batteryOpportunityDue(3600000,0,false,80));
    assert(batteryVersionValid(0x0012));
    constexpr uint16_t voltage=50688; // 3.960 V
    assert(batteryDisplayValue(batteryUnknown,voltage,15974)==62);
    assert(batteryDisplayValue(62,voltage,63*256)==62);
    assert(batteryDisplayValue(62,voltage,61*256)==62);
    assert(batteryDisplayValue(62,voltage,64*256)==64);
    assert(batteryDisplayValue(62,voltage,60*256)==60);
    assert(batteryDisplayValue(99,voltage,100*256)==100);
    assert(batteryDisplayValue(100,voltage,99*256)==99);
    assert(batteryDisplayValue(1,voltage,0)==0);
    assert(batteryDisplayValue(0,voltage,256)==1);
    assert(batteryDisplayValue(62,0xffff,62*256)==batteryUnknown);
    assert(batteryDisplayValue(62,0,62*256)==batteryUnknown);
    assert(batteryDisplayValue(62,voltage,25601)==batteryUnknown);
    assert(batteryDisplayValue(batteryUnknown,voltage,62*256)==62);
    // R4.5b conservative software reserve, independent of charger inference.
    assert((!BatteryHealth{3800,50,0}.critical()));
    assert((BatteryHealth{3500,80,0}.critical()));
    assert((BatteryHealth{3600,5,0}.critical()));
    assert((!BatteryHealth{3900,5,0}.critical()));
    assert((BatteryHealth{3500,-1,0}.critical()));
    assert((!BatteryHealth{0,-1,0}.critical()));
    assert((BatteryHealth{3650,50,0}.warning()));
    assert((BatteryHealth{3800,10,0}.warning()));
    assert((!BatteryHealth{3699,20,0}.recovered()));
    assert((!BatteryHealth{3800,9,0}.recovered()));
    assert((!BatteryHealth{4220,-1,0}.recovered()));
    assert((BatteryHealth{3700,10,0}.recovered()));
    auto h=batteryHealth({},48640,50*256,20);
    assert(h.risingSamples==1&&!h.rising());
    h=batteryHealth(h,48650,51*256,20,false);assert(!h.rising());
    h=batteryHealth(h,48650,51*256,20);assert(h.rising());
    assert(healthIntervalMs(true,h)==60000);
    h=batteryHealth(h,48600,51*256,0xffff);assert(!h.rising());
    assert(healthIntervalMs(true,h)==21600000);
    assert((healthIntervalMs(true,BatteryHealth{3690,80,0})==60000));
    assert(!batteryHealth(h,54000,26000,20).rising());
    std::cout << "Battery checks passed (AP3 plus R4.5b reserve and charge trend)\n";
}
