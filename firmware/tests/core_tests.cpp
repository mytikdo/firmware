#include <FlipDoCore.hpp>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

using namespace flipdo;
int checks=0;
void check(bool ok,const char* why) {++checks;if(!ok) throw std::runtime_error(why);}
CivilTime at(int y,int m,int d,int h=9,int min=0) {return {y,m,d,h,min,0,true};}
Engine single(Repeat repeat=Repeat::Daily) {
  Engine e;auto& t=e.state.tasks[0];t.enabled=true;t.name="Test";
  t.firstDay=dayNumber(2026,11,15);t.repeat=repeat;return e;
}
int main() {try {
  setenv("TZ",BerlinTZ,1);tzset();
  check(weekday(dayNumber(2026,11,15))==6,"weekday Sunday");
  check(validCivil(at(2028,2,29)),"leap date");check(!validCivil(at(2027,2,29)),"invalid date");
  for(int year=2000;year<2100;year+=3) for(int month=1;month<=12;++month) {
    auto c=civilDay(dayNumber(year,month,15));check(c.year==year&&c.month==month&&c.day==15,"calendar round trip");
  }
  auto e=single();auto now=at(2026,11,15);
  check(e.update(now),"first cycle");check(e.press(0,false,now),"confirm");
  check(!e.press(0,false,now),"short press idempotent");
  check(e.status(0,now)==Status::Done,"done");
  check(e.press(0,true,now),"undo");check(!e.press(0,true,now),"undo idempotent");
  e.press(0,false,now);
  check(!e.update(at(2026,11,16,5,59)),"not midnight reset");
  check(e.update(at(2026,11,16,6)),"reset at six");check(!e.state.tasks[0].done,"new cycle open");
  e.press(0,false,at(2026,11,16,6));
  check(!e.update(CivilTime{}),"invalid clock no reset");check(e.state.tasks[0].done,"retained without clock");
  check(!e.press(0,true,CivilTime{}),"unknown time blocks edits");
  check(!e.update(at(2026,11,15)),"backwards no reset");check(e.status(0,at(2026,11,15))==Status::ClockUnknown,"backward flagged");
  check(e.status(0,at(2026,11,16,6))==Status::Done,"corrected time recovers");
  check(e.update(at(2026,12,1,6)),"skip weeks to current cycle");
  check(e.state.tasks[0].cycle==dayNumber(2026,12,1),"no queued old cycles");
  e.press(0,false,at(2026,12,1,6));
  check(e.press(0,false,at(2026,12,2,6)),"press advances occurrence before confirming");
  check(e.state.tasks[0].done && e.state.tasks[0].cycle==dayNumber(2026,12,2),"new occurrence confirmed without external tick");
  e=single(Repeat::EveryTwoDays);e.state.tasks[0].firstDay=dayNumber(2026,11,16);
  check(!e.update(now)&&e.status(0,now)==Status::NotDue,"future anchor");
  e.update(at(2026,11,16,6));e.press(0,false,at(2026,11,17,20));
  check(e.update(at(2026,11,18,6)),"late confirmation does not move rhythm");
  check(!e.state.tasks[0].done,"two day reset");
  e=single(Repeat::Weekdays);e.state.tasks[0].weekdays=0x15;
  check(e.status(0,now)==Status::NotDue,"no fabricated past weekday cycle");
  check(e.nextDay(0,now)==dayNumber(2026,11,16),"next Monday");
  e.update(at(2026,11,16,6));e.press(0,false,at(2026,11,16,6));
  check(!e.update(at(2026,11,17,6)),"Tuesday no reset");check(e.update(at(2026,11,18,6)),"Wednesday reset");
  e=single();e.update(at(2026,11,15,5));check(e.status(0,at(2026,11,15,5))==Status::Open,"daily initially available before six");
  auto blob=encode(e.state);Snapshot loaded;check(blob.size()==488,"wire schema length");
  check(decode(blob,loaded),"snapshot round trip");check(encode(loaded)==blob,"no layout dependent bytes");
  auto corrupt=blob;corrupt[13]^=1;check(!decode(corrupt,loaded),"checksum rejects corruption");
  corrupt=blob;corrupt.pop_back();check(!decode(corrupt,loaded),"truncated write rejected");
  corrupt=blob;corrupt[3]='2';check(!decode(corrupt,loaded),"unknown schema rejected");
  check(encode(loaded)==blob,"failed decode leaves state unchanged");
  // Early confirmation targets one scheduled occurrence and survives reboot/start.
  for(const auto repeat : {Repeat::Daily,Repeat::EveryTwoDays,Repeat::Weekdays}) {
    auto early=single(repeat);early.state.tasks[0].firstDay=dayNumber(2026,11,16);
    early.state.tasks[0].weekdays=0x01; // Monday only.
    const auto beforeStart=at(2026,11,15);
    check(early.status(0,beforeStart)==Status::NotDue,"not yet due before first occurrence");
    check(!early.press(0,true,beforeStart),"long on not due is a no-op");
    check(early.press(0,false,beforeStart),"early short accepted");
    check(early.state.tasks[0].earlyDone&&early.state.tasks[0].cycle==dayNumber(2026,11,16),"confirmation targets next occurrence");
    check(early.status(0,beforeStart)==Status::Done,"early confirmation visible");
    check(!early.press(0,false,beforeStart),"early short stays idempotent");
    auto encoded=encode(early.state);Snapshot restored;
    check(encoded.size()==488&&encoded[3]=='2'&&decode(encoded,restored),"early snapshot round trip v2");
    early.state=restored;
    check(early.status(0,CivilTime{})==Status::ClockUnknown&&!early.press(0,true,CivilTime{}),"reboot without time protects early mark");
    check(early.status(0,beforeStart)==Status::Done,"early mark restored after clock confirmation");
    check(early.press(0,true,beforeStart)&&early.status(0,beforeStart)==Status::NotDue,"undo before start returns not due");
    check(encode(early.state)[3]=='1',"no reservation returns to legacy-compatible encoding");
    early.press(0,false,beforeStart);
    check(!early.update(at(2026,11,16,5,59))&&early.status(0,at(2026,11,16,5,59))==Status::Done,"minute before start keeps mark");
    check(early.update(at(2026,11,16,6))&&early.state.tasks[0].done&&!early.state.tasks[0].earlyDone,"start consumes marker without clearing done");
    check(!early.update(at(2026,11,16,6)),"start handled once");
    check(early.status(0,at(2026,11,16,5,59))==Status::ClockUnknown,"backward correction protected after consumed early mark");
    check(early.press(0,true,at(2026,11,16,6))&&early.status(0,at(2026,11,16,6))==Status::Open,"undo after start opens current occurrence");
    early.press(0,false,at(2026,11,16,6));
    const int day=repeat==Repeat::Daily?17:repeat==Repeat::EveryTwoDays?18:23;
    check(early.update(at(2026,11,day,6))&&early.status(0,at(2026,11,day,6))==Status::Open,"following scheduled occurrence resets");
    // No tick while asleep: waking after the reserved occurrence preserves it,
    // waking after a later occurrence exposes the current open task.
    early=single(repeat);early.state.tasks[0].firstDay=dayNumber(2026,11,16);early.state.tasks[0].weekdays=1;
    early.press(0,false,beforeStart);auto saved=early.state;
    check(early.update(at(2026,11,16,12))&&early.status(0,at(2026,11,16,12))==Status::Done,"missed exact start still completed");
    early.state=saved;check(early.update(at(2026,11,day,12))&&!early.state.tasks[0].done,"skip beyond reserved occurrence opens next");
  }
  {
    auto early=single(Repeat::Weekdays);early.state.tasks[0].weekdays=1;
    check(early.press(0,false,now)&&early.state.tasks[0].cycle==dayNumber(2026,11,16),"weekday gap targets actual next selected day");
    auto stored=encode(early.state);Snapshot out;
    auto checksum=[](std::vector<uint8_t>& bytes){uint32_t crc=0xffffffffu;for(size_t n=0;n<bytes.size()-4;++n){crc^=bytes[n];for(int bit=0;bit<8;++bit)crc=(crc>>1)^((crc&1)?0xedb88320u:0u);}crc=~crc;for(int n=0;n<4;++n)bytes[bytes.size()-4+n]=uint8_t(crc>>(8*n));};
    stored[3]='1';checksum(stored);check(!decode(stored,out),"legacy schema cannot carry early flags");
    stored[3]='3';checksum(stored);check(!decode(stored,out),"unknown schema rejected with valid checksum");
    stored=encode(early.state);stored[7]=2;checksum(stored);check(!decode(stored,out),"early marker without done rejected");
    stored=encode(early.state);stored[4]=0;checksum(stored);check(!decode(stored,out),"disabled early task rejected");
    check(!early.press(6,false,now),"invalid row ignored");
    early=single(Repeat::EveryTwoDays);early.state.tasks[0].firstDay=dayNumber(2027,4,1);
    check(early.press(0,false,now)&&early.state.tasks[0].cycle==dayNumber(2027,4,1),"far-future anchor retained");
    check(early.update(at(2027,4,1,6))&&early.state.tasks[0].done,"far-future reservation consumed");
    early=single(Repeat::Weekdays);early.state.tasks[0].firstDay=dayNumber(2026,3,29);early.state.tasks[0].weekdays=0x40;
    check(early.press(0,false,at(2026,3,28)),"early before DST Sunday");
    check(early.update(at(2026,3,29,6))&&early.state.tasks[0].done,"DST Sunday start preserves mark");
    check(early.update(at(2026,4,5,6))&&!early.state.tasks[0].done,"next Sunday resets independent of DST offset");
  }
  Button b;b.begin(false,0);
  check(b.sample(true,100)==ButtonEvent::None,"initial edge debounced");
  b.sample(false,110);b.sample(true,120);b.sample(true,170);
  b.sample(false,200);check(b.sample(false,280)==ButtonEvent::Short,"bounce yields one short");
  check(b.sample(false,1000)==ButtonEvent::None,"no repeats");
  b.sample(true,2000);b.sample(true,2050);check(b.sample(true,5000)==ButtonEvent::None,"no early long event");
  b.sample(false,5001);check(b.sample(false,5081)==ButtonEvent::Long,"long only on release");
  b.begin(true,0);b.sample(false,100);check(b.sample(false,180)==ButtonEvent::None,"held at boot ignored");
  b.sample(true,200);b.sample(true,250);b.sample(false,300);
  check(b.sample(false,380)==ButtonEvent::Short,"boot-held button rearms after stable release");
  b.begin(false,0xfffffff0);b.sample(true,0xfffffff1);b.sample(true,0x30);b.sample(false,0x50);
  check(b.sample(false,0xa0)==ButtonEvent::Short,"millis rollover");
  check(b.lastDurationMs()==95,"duration survives millis rollover");
  // Contact noise below the press threshold must never become a click.
  b.begin(false,0);b.sample(true,100);b.sample(true,149);b.sample(false,150);
  check(b.sample(false,230)==ButtonEvent::None,"49 ms spike ignored");
  b.sample(true,300);b.sample(true,350);b.sample(false,400);
  check(b.sample(false,479)==ButtonEvent::None,"79 ms release not yet accepted");
  check(b.sample(false,480)==ButtonEvent::Short,"release accepted at 80 ms");
  check(b.lastDurationMs()==100,"release debounce excluded from held duration");
  b.sample(true,500);b.sample(true,550);b.sample(false,600);
  check(b.sample(false,680)==ButtonEvent::Short,"separate quick press not suppressed by cooldown");
  // Synthetic release chatter that produced three clicks with the old 30 ms filter.
  b.begin(false,0);int events=0;
  const std::pair<uint32_t,bool> chatter[]={{100,true},{150,true},{200,false},{239,false},
    {240,true},{290,true},{300,false},{339,false},{340,true},{390,true},
    {400,false},{479,false},{480,false},{1000,false}};
  for(const auto& edge:chatter) if(b.sample(edge.second,edge.first)!=ButtonEvent::None) ++events;
  check(events==1,"release chatter produces exactly one click");
  // The release settling interval must not turn a short press into a long press.
  b.begin(false,0);b.sample(true,100);b.sample(true,150);b.sample(false,2099);
  check(b.sample(false,2179)==ButtonEvent::Short,"1999 ms remains short");
  b.sample(true,2300);b.sample(true,2350);b.sample(false,4300);
  check(b.sample(false,4380)==ButtonEvent::Long,"2000 ms is long");
  Clock clock;int64_t utc;
  check(parseUtc("2026-11-15T08:00:00Z",utc),"parse UTC");clock.set(utc,0);
  check(clock.local(0).hour==9,"Berlin winter");
  parseUtc("2026-07-15T08:00:00Z",utc);clock.set(utc,0);check(clock.local(0).hour==10,"Berlin summer");
  check(!parseUtc("2026-02-30T08:00:00Z",utc),"bad UTC date");
  check(!parseUtc("2026-11-15T08:00:00Zjunk",utc),"trailing text");
  // Autumn repeated local hour cannot reopen a completed occurrence.
  e=single();e.state.tasks[0].firstDay=dayNumber(2026,10,24);e.state.tasks[0].startMinute=150;
  parseUtc("2026-10-25T00:30:00Z",utc);clock.set(utc,0);e.update(clock.local(0));e.press(0,false,clock.local(0));
  clock.advance(3600,0);check(!e.update(clock.local(0))&&e.state.tasks[0].done,"DST autumn occurs once");
  // A missing 02:30 in spring is caught at the first valid time after it.
  e=single();e.state.tasks[0].firstDay=dayNumber(2026,3,28);e.state.tasks[0].startMinute=150;
  parseUtc("2026-03-29T00:59:00Z",utc);clock.set(utc,0);e.update(clock.local(0));e.press(0,false,clock.local(0));
  clock.advance(60,0);check(clock.local(0).hour==3&&e.update(clock.local(0)),"DST spring skipped time caught");
  Session s;check(!s.command("demo",0).changed,"demo requires clock");
  s.command("time 2026-11-15T08:00:00Z",0);check(s.command("demo",0).changed,"demo setup");
  check(!s.command("demo",0).changed,"demo cannot overwrite");
  check(s.command("press 1",0).changed,"serial confirm");
  check(!s.command("press 1",0).changed,"serial repeated confirm");
  check(!s.command("press 1junk",0).changed,"strict row parsing");
  check(!s.command("advance 999999999999",0).changed,"reject large jump");
  check(s.command("hold 1",0).changed,"serial undo");
  Session en;
  check(!en.command("demo en",0).changed,"English demo requires clock");
  en.command("time 2026-12-13T12:00:00Z",0);
  check(en.command("demo en",0).changed,"English demo setup");
  const char* englishNames[]={"Feed the rabbits","Fill water bottle","Pack school bag","Read for 20 min","Tidy your room","Water the plants"};
  for(size_t i=0;i<TaskCount;++i) {
    check(en.engine.state.tasks[i].name==englishNames[i],"English demo name");
    check(en.engine.state.tasks[i].repeat==Repeat::Daily && en.engine.state.tasks[i].startMinute==0,"English demo daily");
    check(en.engine.status(i,en.clock.local(0))==Status::Open,"English demo open");
  }
  check(en.command("press 1",0).changed,"English demo confirm");
  auto demoSaved=encode(en.engine.state);
  check(!en.command("demo en",0).changed && encode(en.engine.state)==demoSaved,"English demo does not overwrite");
  check(!en.command("demo en replace extra",0).changed && encode(en.engine.state)==demoSaved,"English demo rejects trailing arguments");
  check(!en.command("demo replace",0).changed && encode(en.engine.state)==demoSaved,"English demo rejects unconfirmed replacement");
  check(en.command("demo en replace",0).changed && en.engine.status(0,en.clock.local(0))==Status::Open,"Explicit English demo replacement");
  auto saved=s.engine.state;Session reboot;reboot.engine.state=saved;
  check(reboot.engine.status(0,reboot.clock.local(0))==Status::ClockUnknown,"boot never trusts saved time");
  std::cout<<"PASS: "<<checks<<" assertions (calendar, schedules, persistence, inputs, DST, console)\n";return 0;
} catch(const std::exception& e) {std::cerr<<"FAIL after "<<checks<<": "<<e.what()<<"\n";return 1;}}
