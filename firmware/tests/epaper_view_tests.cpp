#include "TikDoDisplayView.hpp"
#include <cassert>
#include <iostream>
int main() {
    using namespace flipdo;
    Engine engine;
    CivilTime now{2026,12,8,9,0,0,true};
    auto make=[&](bool ready=true,bool dirty=false,bool setup=false,bool training=false){
        return tikdo::makeDisplayView(engine,now,ready,dirty,setup,training);
    };
    auto empty=make();
    assert(empty.rows[0].status==Status::Empty);
    engine.demo(now);
    auto a=make();
    assert(a!=empty && a.rows[0].status==Status::Open);
    assert(a.rows[0].nextStart.empty());
    assert(a.rows[2].status==Status::NotDue && a.rows[2].nextStart=="Ab 16:00 Uhr");
    assert(a.rows[5].status==Status::NotDue && a.rows[5].nextStart=="Ab 09.12. 06:00 Uhr");
    assert(a.footerIsDate && a.footer=="Di, 08.12.");
    auto withBattery=tikdo::makeDisplayView(engine,now,true,false,false,false,62);
    assert(withBattery.batteryPercent==62 && withBattery!=a && withBattery.rows==a.rows);
    assert(withBattery.footer==a.footer);
    const auto warning=tikdo::makeDisplayView(engine,now,true,false,false,false,10,{3650,10,0});
    assert(warning.batteryWarning && warning.footer=="Akku laden" && warning.rows==a.rows);
    const auto charge=tikdo::makeDisplayView(engine,now,true,false,false,false,62,{3900,62,2});
    assert(charge.chargeTrend && !charge.batteryWarning && charge.rows==a.rows);
    assert(tikdo::makeDisplayView(engine,now,true,false,false,false,101)==a);
    auto clockUnknown=now; clockUnknown.valid=false;
    auto batteryAndWarning=tikdo::makeDisplayView(engine,clockUnknown,true,false,false,false,62);
    assert(batteryAndWarning.batteryPercent==62 && batteryAndWarning.footer=="Datum/Uhrzeit einstellen");
    assert(tikdo::germanDate({2026,3,1,0,0,0,true})=="So, 01.03.");
    assert(tikdo::germanDate({2026,12,15,0,0,0,true})=="Di, 15.12.");
    assert(tikdo::germanDate({2026,12,31,0,0,0,true})=="Do, 31.12.");
    ++now.second;
    assert(make()==a); // ticking seconds are not a visual change
    assert(engine.press(0,false,now));
    auto done=make();
    assert(done!=a && done.rows[0].status==Status::Done && done.rows[0].nextStart.empty());
    assert(!engine.press(0,false,now)); assert(make()==done);
    assert(engine.press(0,true,now)); assert(make()==a);
    assert(engine.press(0,false,now));
    engine.state.tasks[0].name="Hasen füttern";
    auto renamed=make(); assert(renamed!=done && renamed.rows[0].status==Status::Done);
    assert(renamed.rows[0].name=="Hasen füttern");
    assert(make(true,true).footer=="Nicht gespeichert");
    assert(make(false,true).footer=="Speicher prüfen");
    assert(make(true,false,true)!=renamed);
    assert(make(true,false,true,true)!=make(true,false,true));
    auto bytes=encode(engine.state); Snapshot restored;
    assert(decode(bytes,restored)); Engine copy; copy.state=restored;
    assert(tikdo::makeDisplayView(copy,now,true,false,false,false)==renamed);
    now.valid=false; auto unknown=make();
    assert(unknown.rows[0].status==Status::ClockUnknown && unknown.rows[0].name=="Hasen füttern");
    assert(unknown.footer=="Datum/Uhrzeit einstellen" && !unknown.footerIsDate);
    for(const auto& row:unknown.rows) assert(row.nextStart.empty());
    now={2026,12,9,6,0,0,true}; assert(engine.update(now));
    auto next=make(); assert(next.rows[0].status==Status::Open && next!=renamed);
    assert(next.rows[0].nextStart.empty());
    assert(next.footer=="Mi, 09.12." && next.footerIsDate);
    assert(engine.press(5,false,now));
    auto nonDailyDone=make();
    assert(nonDailyDone.rows[5].status==Status::Done);
    assert(nonDailyDone.rows[5].nextStart=="Nächster Start: 11.12. 06:00");
    // Hidden next-start data must not produce unnecessary refreshes.
    Engine single; single.state.tasks[0]=engine.state.tasks[0];
    single.state.tasks[0].startMinute=600; single.state.tasks[0].done=false;
    single.state.tasks[0].cycle=dayNumber(2026,12,8);
    auto before=tikdo::makeDisplayView(single,{2026,12,9,9,59,59,true},true,false,false,false);
    single.update({2026,12,9,10,0,0,true});
    auto after=tikdo::makeDisplayView(single,{2026,12,9,10,0,0,true},true,false,false,false);
    assert(before.rows[0].status==Status::Open && after.rows[0].status==Status::Open);
    assert(before==after);
    engine.state.tasks[0].enabled=false; assert(make().rows[0]==tikdo::DisplayRow{});
    std::cout<<"PASS: ePaper view states, refresh equality, UTF-8 name, NVS roundtrip, clock, rollover, setup, storage warnings, removal\n";
}
