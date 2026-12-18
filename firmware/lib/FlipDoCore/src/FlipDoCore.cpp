#include <TikDoVersion.hpp>
#include "FlipDoCore.hpp"
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace flipdo {
bool validCivil(const CivilTime& t) {
  if (!t.valid || t.year < 2000 || t.year > 2099 || t.month < 1 || t.month > 12 ||
      t.hour < 0 || t.hour > 23 || t.minute < 0 || t.minute > 59 || t.second < 0 || t.second > 59) return false;
  const int lengths[] = {31,28,31,30,31,30,31,31,30,31,30,31};
  const bool leap = t.year % 4 == 0 && (t.year % 100 != 0 || t.year % 400 == 0);
  return t.day >= 1 && t.day <= lengths[t.month-1] + (t.month == 2 && leap ? 1 : 0);
}
int32_t dayNumber(int y, int m, int d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yo = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return era * 146097 + static_cast<int>(yo*365 + yo/4 - yo/100 + doy) - 719468;
}
CivilTime civilDay(int32_t days) {
  int z = days + 719468;
  const int era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yo = (doe - doe/1460 + doe/36524 - doe/146096) / 365;
  int y = static_cast<int>(yo) + era*400;
  const unsigned doy = doe - (365*yo + yo/4 - yo/100);
  const unsigned mp = (5*doy+2)/153;
  const int d = doy - (153*mp+2)/5+1;
  const int m = static_cast<int>(mp) + (mp < 10 ? 3 : -9);
  y += m <= 2;
  return {y,m,d,0,0,0,true};
}
int weekday(int32_t day) { return ((day + 3) % 7 + 7) % 7; }
int32_t Engine::cycleFor(const Task& t, const CivilTime& n) const {
  if (!t.enabled || !validCivil(n)) return NoCycle;
  const int32_t today = dayNumber(n.year,n.month,n.day);
  const int32_t cutoff = today - (n.hour*60+n.minute < t.startMinute ? 1 : 0);
  if (t.repeat == Repeat::Daily) {
    // Daily tasks are available immediately on their first setup day.
    if (today < t.firstDay) return NoCycle;
    return cutoff;
  }
  if (cutoff < t.firstDay) return NoCycle;
  if (t.repeat == Repeat::EveryTwoDays) return t.firstDay + ((cutoff-t.firstDay)/2)*2;
  for (int k=0; k<7 && cutoff-k >= t.firstDay; ++k)
    if (t.weekdays & (1u << weekday(cutoff-k))) return cutoff-k;
  return NoCycle;
}
bool Engine::wouldUpdate(const CivilTime& now) const {
  if(!validCivil(now))return false;
  for(const auto& t:state.tasks){
    const auto cycle=cycleFor(t,now);
    if(cycle!=NoCycle && (t.cycle==NoCycle || cycle>t.cycle || (cycle==t.cycle && t.earlyDone)))return true;
  }
  return false;
}
bool Engine::update(const CivilTime& now) {
  if (!validCivil(now)) return false;
  bool changed = false;
  for (auto& t : state.tasks) {
    const int32_t cycle = cycleFor(t, now);
    // Never replay an older cycle after a backwards time correction.
    if (cycle != NoCycle && (t.cycle == NoCycle || cycle > t.cycle)) {
      t.cycle = cycle; t.done = false; t.earlyDone = false; changed = true;
    } else if (cycle != NoCycle && cycle == t.cycle && t.earlyDone) {
      // Reaching the already-confirmed occurrence consumes the reservation, not the checkmark.
      t.earlyDone = false; changed = true;
    }
  }
  return changed;
}
Status Engine::status(size_t row, const CivilTime& now) const {
  if (row >= TaskCount || !state.tasks[row].enabled) return Status::Empty;
  if (!validCivil(now)) return Status::ClockUnknown;
  const auto& t = state.tasks[row];
  const int32_t current = cycleFor(t, now);
  if (t.earlyDone && t.done && current < t.cycle && nextDay(row,now) == t.cycle) return Status::Done;
  if (t.cycle != NoCycle && current < t.cycle) return Status::ClockUnknown;
  if (current == NoCycle) return Status::NotDue;
  return current == t.cycle && t.done ? Status::Done : Status::Open;
}
bool Engine::press(size_t row, bool longPress, const CivilTime& now) {
  if (row >= TaskCount) return false;
  const bool changed = update(now);
  const auto s = status(row,now);
  auto& task = state.tasks[row];
  if (s == Status::NotDue && !longPress) {
    const int32_t next = nextDay(row,now);
    if (next == NoCycle || next > dayNumber(2099,12,31)) return changed;
    task.cycle = next; task.done = true; task.earlyDone = true;
    return true;
  }
  if (s != Status::Open && s != Status::Done) return changed;
  if (longPress && task.earlyDone) {
    task.cycle = NoCycle; task.done = false; task.earlyDone = false;
    update(now);
    return true;
  }
  const bool done = !longPress;
  if (state.tasks[row].done == done) return changed;
  state.tasks[row].done = done; return true;
}
int32_t Engine::nextDay(size_t row, const CivilTime& now) const {
  if (row >= TaskCount || !validCivil(now) || !state.tasks[row].enabled) return NoCycle;
  const auto& t = state.tasks[row];
  const int32_t today = dayNumber(now.year,now.month,now.day);
  const int32_t first=std::max(today,t.firstDay);
  for (int k=0; k<16; ++k) {
    int32_t day = first+k;
    if (day == today && now.hour*60+now.minute >= t.startMinute) continue;
    if (t.repeat == Repeat::EveryTwoDays && (day-t.firstDay)%2) continue;
    if (t.repeat == Repeat::Weekdays && !(t.weekdays & (1u << weekday(day)))) continue;
    return day;
  }
  return NoCycle;
}
bool Engine::configured() const {
  for (const auto& t : state.tasks) if (t.enabled) return true;
  return false;
}
void Engine::demo(const CivilTime& now, bool english) {
  if (!validCivil(now)) return;
  const char* names[] = {"Hasen fuettern","Trinkflasche fuellen","Ranzen packen","Lesen","Zimmer aufraeumen","Pflanzen giessen"};
  const char* englishNames[] = {"Feed the rabbits","Fill water bottle","Pack school bag","Read for 20 min","Tidy your room","Water the plants"};
  const int start[] = {360,360,960,1020,960,360};
  const auto day = dayNumber(now.year,now.month,now.day);
  for (size_t i=0; i<TaskCount; ++i) {
    auto& t = state.tasks[i]; t = Task{};
    t.name=english?englishNames[i]:names[i]; t.enabled=true; t.firstDay=day; t.startMinute=english?0:start[i];
  }
  if(english) {update(now);return;} // six daily tasks, active all day\n  state.tasks[1].repeat=Repeat::Weekdays; state.tasks[1].weekdays=0x1f;
  state.tasks[2].repeat=Repeat::Weekdays; state.tasks[2].weekdays=0x1f;
  state.tasks[4].repeat=Repeat::Weekdays; state.tasks[4].weekdays=0x15;
  state.tasks[5].repeat=Repeat::EveryTwoDays; state.tasks[5].firstDay=day+1;
  update(now);
}

static void put32(std::vector<uint8_t>& v, uint32_t x) {
  for (int i=0;i<4;++i) v.push_back(static_cast<uint8_t>(x>>(8*i)));
}
static uint32_t get32(const std::vector<uint8_t>& v, size_t& at) {
  uint32_t x=0; for(int i=0;i<4;++i) x |= uint32_t(v[at++])<<(8*i); return x;
}
static uint32_t crc32(const std::vector<uint8_t>& v, size_t size) {
  uint32_t c=0xffffffffu;
  for(size_t i=0;i<size;++i) {
    c ^= v[i]; for(int bit=0;bit<8;++bit) c=(c>>1)^((c&1)?0xedb88320u:0u);
  }
  return ~c;
}
std::vector<uint8_t> encode(const Snapshot& s) {
  const bool early=std::any_of(s.tasks.begin(),s.tasks.end(),[](const Task& t){return t.earlyDone;});
  std::vector<uint8_t> v{'F','D','0',static_cast<uint8_t>(early?'2':'1')};
  for (const auto& t:s.tasks) {
    v.push_back(t.enabled); v.push_back(static_cast<uint8_t>(t.repeat));
    v.push_back(t.weekdays); v.push_back((t.done?1:0)|(t.earlyDone?2:0));
    put32(v,t.startMinute); put32(v,static_cast<uint32_t>(t.firstDay));
    put32(v,static_cast<uint32_t>(t.cycle));
    for(size_t i=0;i<64;++i) v.push_back(i<t.name.size() && i<63 ? t.name[i] : 0);
  }
  put32(v,crc32(v,v.size())); return v;
}
bool decode(const std::vector<uint8_t>& v, Snapshot& out) {
  if(v.size()!=488 || v[0]!='F'||v[1]!='D'||v[2]!='0'||(v[3]!='1'&&v[3]!='2')) return false;
  size_t at=v.size()-4;
  if(get32(v,at)!=crc32(v,v.size()-4)) return false;
  Snapshot next; at=4;
  for(auto& t:next.tasks) {
    const auto enabled=v[at++], repeat=v[at++], mask=v[at++], done=v[at++];
    const uint32_t minute=get32(v,at);
    t.firstDay=static_cast<int32_t>(get32(v,at)); t.cycle=static_cast<int32_t>(get32(v,at));
    size_t len=0; while(len<64 && v[at+len]) ++len;
    if(len==64 || enabled>1 || repeat>2 || mask>127 || done>3 || done==2 || (v[3]=='1' && done>1) || minute>=1440) return false;
    if(enabled && (len==0 || t.firstDay<10957 || t.firstDay>47481 || (repeat==2 && mask==0))) return false;
    if(t.cycle!=NoCycle && (t.cycle<10956 || t.cycle>47481)) return false;
    if(done && t.cycle==NoCycle) return false;
    if((done&2) && (!enabled || t.cycle<t.firstDay)) return false;
    t.name=std::string(reinterpret_cast<const char*>(&v[at]),len); at+=64;
    t.enabled=enabled; t.repeat=static_cast<Repeat>(repeat); t.weekdays=mask;
    t.done=(done&1)!=0; t.earlyDone=(done&2)!=0; t.startMinute=static_cast<uint16_t>(minute);
  }
  out=next; return true;
}
void Button::begin(bool down, uint32_t now) {
  raw_=stable_=down; armed_=!down; pressing_=false; changedAt_=now;
  lastDurationMs_=0;
}
void Button::beginWake(bool down, uint32_t now) {
  raw_=down; stable_=armed_=pressing_=true; changedAt_=pressedAt_=now;
  lastDurationMs_=0;
}
void Button::beginBootWake(bool down, uint32_t now) {
  beginWake(down,now);
  // millis() starts anew on a deep-sleep boot; do not count time asleep.
  if(down) pressedAt_=0;
}
ButtonEvent Button::finishWakeShort(uint32_t now) {
  raw_=false; stable_=true; armed_=pressing_=false; changedAt_=now;
  lastDurationMs_=0; // pulse ended before observation; duration unknown
  return ButtonEvent::Short;
}
ButtonEvent Button::finishCapturedWake(bool down, uint32_t now, uint32_t duration) {
  raw_=down; stable_=true; armed_=pressing_=false; changedAt_=now;
  lastDurationMs_=duration;
  return duration>=LongPressMs ? ButtonEvent::Long : ButtonEvent::Short;
}
ButtonEvent Button::sample(bool down, uint32_t now, uint32_t pressDebounceMs) {
  if(down!=raw_) { raw_=down; changedAt_=now; }
  // A release must remain stable longer: short contact gaps belong to the
  // current press. No global cooldown, so separate deliberate presses still work.
  const uint32_t settle = raw_ ? pressDebounceMs : ReleaseDebounceMs;
  if(raw_==stable_ || uint32_t(now-changedAt_)<settle) return ButtonEvent::None;
  stable_=raw_;
  if(!armed_) { if(!stable_) armed_=true; return ButtonEvent::None; }
  if(stable_) { pressing_=true; pressedAt_=changedAt_; return ButtonEvent::None; }
  if(!pressing_) return ButtonEvent::None;
  pressing_=false;
  lastDurationMs_=uint32_t(changedAt_-pressedAt_);
  return lastDurationMs_>=LongPressMs ? ButtonEvent::Long : ButtonEvent::Short;
}
void Clock::set(int64_t epoch,uint64_t uptime,bool routineSync) {
  if(!routineSync || !valid_) ++adjustmentRevision_;
  epoch_=epoch;phaseMs_=0;uptime_=uptime;valid_=true;
}
int64_t Clock::utcMillis(uint64_t now) const {
  if(!valid_ || now<uptime_) return -1;
  return epoch_*1000+phaseMs_+static_cast<int64_t>(now-uptime_);
}
bool Clock::restoreMillis(int64_t ms,uint64_t now) {
  if(ms<946684800000LL || ms>2145916799999LL) return false;
  epoch_=ms/1000;phaseMs_=uint16_t(ms%1000);uptime_=now;valid_=true;
  return true; // continuous clock: not an explicit correction
}
bool Clock::advance(int64_t seconds,uint64_t uptime) {
  if(!valid_ || seconds < -3153600000LL || seconds > 3153600000LL) return false;
  const int64_t next=utcMillis(uptime)/1000+seconds;
  // Prototype range also works with a 32-bit time_t in older ESP32 frameworks.
  if(next<946684800LL || next>2145916799LL) return false;
  set(next,uptime); return true;
}
CivilTime Clock::local(uint64_t uptime) const {
  if(!valid_) return {};
  const int64_t seconds=utcMillis(uptime)/1000;
  if(seconds<946684800LL || seconds>2145916799LL) return {};
  const time_t raw=static_cast<time_t>(seconds); tm t{};
  if(!localtime_r(&raw,&t)) return {};
  return {t.tm_year+1900,t.tm_mon+1,t.tm_mday,t.tm_hour,t.tm_min,t.tm_sec,true};
}
bool parseUtc(const std::string& text,int64_t& epoch) {
  if(text.size()!=20 || text[4]!='-'||text[7]!='-'||text[10]!='T'||text[13]!=':'||text[16]!=':'||text[19]!='Z') return false;
  for(size_t i=0;i<text.size();++i)
    if(i!=4&&i!=7&&i!=10&&i!=13&&i!=16&&i!=19 && (text[i]<'0'||text[i]>'9')) return false;
  CivilTime t; t.valid=true;
  if(std::sscanf(text.c_str(),"%d-%d-%dT%d:%d:%dZ",&t.year,&t.month,&t.day,&t.hour,&t.minute,&t.second)!=6 || !validCivil(t)) return false;
  epoch=static_cast<int64_t>(dayNumber(t.year,t.month,t.day))*86400+t.hour*3600+t.minute*60+t.second;
  return epoch>=946684800LL && epoch<=2145916799LL;
}
std::string Session::render(uint64_t uptime) const {
  const auto now=clock.local(uptime); std::ostringstream out;
  out << "\nTikDo " TIKDO_VERSION " | Alpha | Europe/Berlin\n";
  if(!validCivil(now)) out << "Uhrzeit pruefen: time YYYY-MM-DDTHH:MM:SSZ (UTC)\n";
  else { char b[40]; std::snprintf(b,sizeof(b),"%04d-%02d-%02d %02d:%02d:%02d",now.year,now.month,now.day,now.hour,now.minute,now.second); out<<b<<"\n"; }
  const char* labels[]={"leer","Uhrzeit pruefen","noch nicht faellig","offen","erledigt"};
  for(size_t i=0;i<TaskCount;++i) {
    const auto& t=engine.state.tasks[i]; const auto s=engine.status(i,now);
    out << i+1 << " | " << labels[static_cast<int>(s)] << " | " << t.name;
    if(t.enabled && s!=Status::ClockUnknown) {
      const auto next=engine.nextDay(i,now);
      if(next!=NoCycle) { auto d=civilDay(next); char b[40];std::snprintf(b,sizeof(b)," | naechster Start %02d.%02d. %02d:%02d",d.day,d.month,t.startMinute/60,t.startMinute%60);out<<b; }
    }
    out<<"\n";
  }
  if(!engine.configured()) out<<"Noch keine Aufgaben. Nach dem Zeitsetzen: demo\n";
  return out.str();
}
Reply Session::command(const std::string& line,uint64_t uptime) {
  Reply r; r.changed=tick(uptime); std::istringstream in(line); std::string cmd,arg,extra;
  in>>cmd;
  if(cmd=="help" || cmd.empty()) {
    r.text="status | time YYYY-MM-DDTHH:MM:SSZ | demo [en [replace]] | press 1..6 | hold 1..6\nadvance SEKUNDEN | clock invalid | restart | help\nZeitformat UTC; Anzeige Berlin. hold simuliert >=2 s. Physisch: Aktion beim Loslassen.\n";
  } else if(cmd=="status") r.text=render(uptime);
  else if(cmd=="time") {
    int64_t epoch; in>>arg;
    if((in>>extra)||!parseUtc(arg,epoch)) r.text="Ungueltige UTC-Zeit (2000 bis 2037). Beispiel: time 2026-11-15T08:00:00Z\n";
    else {clock.set(epoch,uptime);r.changed=engine.update(clock.local(uptime))||r.changed;r.text=render(uptime);}
  } else if(cmd=="demo") {
    std::string mode, confirmation;
    in>>mode;
    in>>confirmation;
    const bool english=mode=="en";
    const bool replace=english && confirmation=="replace";
    if((!mode.empty() && !english) || (!confirmation.empty() && !replace) || (in>>extra))
      r.text="Syntax: demo | demo en | demo en replace\n";
    else if(!validCivil(clock.local(uptime))) r.text="Zuerst Uhrzeit setzen.\n";
    else if(engine.configured() && !replace) r.text="Aufgaben bereits eingerichtet; demo ueberschreibt sie nicht. Fuer bewussten Ersatz: demo en replace\n";
    else {engine.demo(clock.local(uptime),english);r.changed=true;r.text=render(uptime);}
  } else if(cmd=="press"||cmd=="hold") {
    int row=0;
    if(!(in>>row)||(in>>extra)||row<1||row>6) r.text="Zeile muss 1 bis 6 sein.\n";
    else {r.changed=engine.press(row-1,cmd=="hold",clock.local(uptime))||r.changed;r.text=render(uptime);}
  } else if(cmd=="advance") {
    int64_t delta=0;
    if(!(in>>delta)||(in>>extra)||!clock.advance(delta,uptime)) r.text="Uhr fehlt oder Zeitsprung ausserhalb 2000..2037.\n";
    else {r.changed=engine.update(clock.local(uptime))||r.changed;r.text=render(uptime);}
  } else if(cmd=="clock") {
    in>>arg;
    if(arg!="invalid"||(in>>extra)) r.text="Syntax: clock invalid\n";
    else {clock.invalidate();r.text=render(uptime);}
  } else if(cmd=="restart" && !(in>>extra)) {r.restart=true;r.text="Neustart: Aufgaben bleiben, Uhr muss neu bestaetigt werden.\n";}
  else r.text="Unbekannter Befehl. help zeigt die Befehle.\n";
  return r;
}
} // namespace flipdo
