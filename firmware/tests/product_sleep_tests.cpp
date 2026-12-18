#include "TikDoProductSleep.hpp"
#include <cassert>
#include <cstdlib>
#include <ctime>
#include <iostream>
using namespace tikdo;
using namespace flipdo;
int main() {
    setenv("TZ",BerlinTZ,1);tzset();
    int64_t epoch=0;assert(parseUtc("2026-12-12T04:59:59Z",epoch));
    Session s;s.clock.set(epoch,0);s.engine.demo(s.clock.local(0));s.tick(0);
    const auto now=s.clock.utcMillis(250);
    Clock restored;assert(restored.restoreMillis(now,10));
    assert(restored.utcMillis(760)==(epoch+1)*1000);
    assert(restored.untilNextMinuteMs(10)==750);
    assert(restored.adjustmentRevision()==0);
    assert(!restored.restoreMillis(0,0));
    assert(productScheduleMs(s,250,600000)==750);
    s.tick(1000);s.engine.press(0,false,s.clock.local(1000));
    auto v=makeDisplayView(s.engine,s.clock.local(1000),true,false,false,false,75);
    ProductRecord r{};const auto stateHash=snapshotHash(s.engine.state);
    assert(packProduct(r,v,2,s.clock.utcMillis(1234),{75,76,5000},7200000,stateHash,123456,{epoch,-10000,5000,2,1}));
    assert(r.networkOpportunityMs==123456&&r.networkDiagnostics.deltaMs==-10000&&r.networkDiagnostics.count==2);
    assert(validProduct(r)&&productView(r)==v&&r.stateHash==stateHash);
    auto withCharge=v;withCharge.chargeTrend=true;withCharge.batteryWarning=true;
    assert(packProduct(r,withCharge,2,now,{75,76,5000,{3650,76,2}},7200000,stateHash));
    assert(validProduct(r)&&productView(r)==withCharge&&r.batteryMv==3650&&r.risingSamples==2);
    assert(!packProduct(r,makeChargeView(true),0,now,{75,76,0},1,stateHash));
    assert(packProduct(r,v,2,s.clock.utcMillis(1234),{75,76,5000},7200000,stateHash,123456,{epoch,-10000,5000,2,1}));
    uint32_t elapsed=0;assert(productElapsed(r,r.wallMs+100000,elapsed)&&elapsed==100000);
    assert(!productElapsed(r,r.wallMs-1,elapsed));
    assert(!productElapsed(r,r.wallMs+productMaxElapsedMs+1,elapsed));
    assert(remainingMs(7200000,100000)==7100000&&remainingMs(5,10)==0&&remainingMs(UINT32_MAX,500)==UINT32_MAX);
    assert(ageAfterSleep(5000,100000)==105000&&ageAfterSleep(UINT32_MAX-1,100)==UINT32_MAX);
    const auto original=r;r.rows[0].name[0]^=1;assert(!validProduct(r));r=original;
    r.partials=5;assert(!validProduct(r));
    assert(!packProduct(r,v,5,now,{75,76,5000},1,stateHash));
    auto invalid=v;invalid.rows[0].name=std::string(64,'x');assert(!packProduct(r,invalid,0,now,{75,76,0},1,stateHash));
    invalid=v;invalid.setup=true;assert(!packProduct(r,invalid,0,now,{75,76,0},1,stateHash));
    assert(!packProduct(r,v,0,now,{74,76,0},1,stateHash));
    Snapshot decoded;assert(decode(encode(s.engine.state),decoded));assert(snapshotHash(decoded)==stateHash);
    decoded.tasks[0].done=false;assert(snapshotHash(decoded)!=stateHash);
    SleepGate g;g.enabled=g.buttonsIdle=g.displayIdle=g.radioIdle=g.serialIdle=true;g.idleMs=sleepIdleMs;
    assert(productSleepDuration(g,21600000,86400000,7200000)==7200000);
    assert(productSleepDuration(g,21600000,UINT32_MAX,UINT32_MAX)==21600000);
    g.usb=true;assert(productSleepDuration(g,60000,60000,60000)==0);g.usb=false;
    g.dirty=true;assert(productSleepDuration(g,60000,60000,60000)==0);g.dirty=false;
    assert(productSleepDuration(g,0,60000,60000)==0);
    assert(productSleepDuration(g,60000,60000,10)==0);
    Session midnight;assert(parseUtc("2026-12-12T22:59:59Z",epoch));midnight.clock.set(epoch,0);
    assert(productScheduleMs(midnight,500,3600000)==500);
    Session dst;assert(parseUtc("2026-03-29T00:59:59Z",epoch));dst.clock.set(epoch,0);
    dst.engine.state.tasks[0].enabled=true;dst.engine.state.tasks[0].name="Test";
    dst.engine.state.tasks[0].firstDay=dayNumber(2026,3,29);dst.engine.state.tasks[0].startMinute=150;
    dst.tick(0);assert(productScheduleMs(dst,0,60000)==1000);
    assert(preflightWakeMs(3600000,7200000,0)==3300000);
    assert(preflightWakeMs(3600000,7200000,3500000)==3500000);
    assert(preflightWakeMs(3600000,7200000,4000000)==3600000);
    assert(preflightWakeMs(120000,7200000,0)==0);
    assert(preflightWakeMs(7200000,7200000,0)==7200000);
    Session guard;assert(parseUtc("2026-12-12T04:59:59Z",epoch));guard.clock.set(epoch,0);
    guard.engine.demo(guard.clock.local(0));guard.tick(0);
    const auto old=encode(guard.engine.state);
    assert(!guard.engine.wouldUpdate(guard.clock.local(0)));
    assert(guard.engine.wouldUpdate(guard.clock.local(1000)));
    assert(encode(guard.engine.state)==old);
    guard.clock.set(epoch-20,1000,true);
    assert(!guard.engine.wouldUpdate(guard.clock.local(1000)));
    assert(!guard.tick(1000)&&encode(guard.engine.state)==old);
    Button b;b.beginWake(false,0);assert(b.sample(false,79)==ButtonEvent::None);
    assert(b.sample(false,80)==ButtonEvent::Short);assert(b.sample(false,100)==ButtonEvent::None);
    std::cout<<"R4.4 RTC record, clock phase, schedule, persistence, gates and wake gesture passed\n";
}
