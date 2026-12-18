#include "FlipDoSetup.hpp"
#include <algorithm>
#include <cstdio>
#include <sstream>

namespace flipdo {
static ApiReply error(int code,const std::string& message) {
  return {code,"{\"ok\":false,\"error\":"+jsonString(message)+"}"};
}
std::string jsonString(const std::string& s) {
  std::string out="\"";
  for(unsigned char c:s) {
    if(c=='"'||c=='\\') {out+='\\';out+=char(c);}
    else if(c<32) {char b[7];std::snprintf(b,sizeof(b),"\\u%04x",c);out+=b;}
    else out+=char(c);
  }
  return out+'"';
}
bool decodeForm(const std::string& body,Form& out) {
  if(body.size()>8192) return false;
  auto hex=[](char c)->int {if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;if(c>='A'&&c<='F')return c-'A'+10;return -1;};
  auto decode=[&](const std::string& s,std::string& d) {
    for(size_t i=0;i<s.size();++i) {
      if(s[i]=='+') d+=' ';
      else if(s[i]=='%') {
        if(i+2>=s.size()||hex(s[i+1])<0||hex(s[i+2])<0) return false;
        const char c=char(hex(s[i+1])*16+hex(s[i+2]));if(!c) return false;
        d+=c;i+=2;
      } else {if(!s[i]) return false;d+=s[i];}
    }
    return true;
  };
  Form next;size_t start=0;
  while(start<body.size()) {
    auto end=body.find('&',start);if(end==std::string::npos)end=body.size();
    auto eq=body.find('=',start);if(eq==std::string::npos||eq>=end)return false;
    std::string key,value;
    if(!decode(body.substr(start,eq-start),key)||!decode(body.substr(eq+1,end-eq-1),value)||key.empty()||next.count(key))return false;
    next[key]=value;if(next.size()>64)return false;start=end+1;
  }
  out=next;return true;
}
bool validTaskName(const std::string& s) {
  if(s.empty()||s.size()>63) return false;
  size_t chars=0;
  for(size_t i=0;i<s.size();) {
    const auto c=static_cast<unsigned char>(s[i++]);uint32_t cp=c;int extra=0;
    if(c<0x80) {if(c<32||c==127)return false;}
    else if(c>=0xc2&&c<=0xdf){extra=1;cp=c&31;}
    else if(c>=0xe0&&c<=0xef){extra=2;cp=c&15;}
    else if(c>=0xf0&&c<=0xf4){extra=3;cp=c&7;}
    else return false;
    for(int k=0;k<extra;++k) {
      if(i==s.size())return false;
      const auto b=static_cast<unsigned char>(s[i++]);
      if((b&0xc0)!=0x80)return false;
      cp=(cp<<6)|(b&63);
    }
    if((extra==1&&cp<0x80)||(extra==2&&cp<0x800)||(extra==3&&cp<0x10000)||
       (cp>=0xd800&&cp<=0xdfff)||cp>0x10ffff||(cp>=0x80&&cp<=0x9f)||
       (cp>=0x202a&&cp<=0x202e)||(cp>=0x2066&&cp<=0x2069))return false;
    if(++chars>32)return false;
  }
  return true;
}
std::string configRevision(const Snapshot& s) {
  auto copy=s;for(auto& t:copy.tasks){t.cycle=NoCycle;t.done=false;t.earlyDone=false;}
  const auto b=encode(copy);char out[9];
  std::snprintf(out,sizeof(out),"%02x%02x%02x%02x",b[b.size()-4],b[b.size()-3],b[b.size()-2],b.back());
  return out;
}
static std::string date(int32_t d) {
  if(d==NoCycle||d==0)return "";
  const auto c=civilDay(d);char b[20];
  std::snprintf(b,sizeof(b),"%04d-%02d-%02d",c.year,c.month,c.day);return b;
}
static std::string field(const Form& f,const std::string& key) {const auto i=f.find(key);return i==f.end()?"":i->second;}
static bool number(const std::string& s,int& n) {
  if(s.empty()||s.size()>6)return false;
  n=0;for(char c:s){if(c<'0'||c>'9')return false;n=n*10+c-'0';}return true;
}
static bool minute(const std::string& s,uint16_t& result) {
  if(s.size()!=5||s[2]!=':')return false;
  int h,m;
  if(!number(s.substr(0,2),h)||!number(s.substr(3),m)||h>23||m>59)return false;
  result=uint16_t(h*60+m);return true;
}
static std::string trimmed(std::string s) {
  const auto a=s.find_first_not_of(" \t\r\n");if(a==std::string::npos)return "";
  return s.substr(a,s.find_last_not_of(" \t\r\n")-a+1);
}
SetupService::SetupService(Session& session,std::function<bool(const Snapshot&)> write):session_(session),write_(std::move(write)){}
void SetupService::open(const std::string& token,uint64_t now) {
  token_=token;touched_=now;open_=true;training_=trainingDone_=false;
  lastId_.clear();lastBody_.clear();lastReply_.clear();
}
void SetupService::close(){open_=false;training_=trainingDone_=false;token_.clear();}
bool SetupService::active(uint64_t now){if(open_&&now-touched_>=IdleMs)close();return open_;}
bool SetupService::trainingButton(size_t row,bool longPress) {
  if(!training_)return false;
  if(row==0)trainingDone_=!longPress;
  return true;
}
std::string SetupService::stateJson(const Snapshot& state,const CivilTime& time) const {
  Engine e;e.state=state;std::ostringstream o;
  o<<"{\"revision\":"<<jsonString(configRevision(state))<<",\"clockValid\":"<<(validCivil(time)?"true":"false")<<",\"localTime\":";
  char b[30]="";if(validCivil(time))std::snprintf(b,sizeof(b),"%04d-%02d-%02dT%02d:%02d:%02d",time.year,time.month,time.day,time.hour,time.minute,time.second);
  o<<jsonString(b)<<",\"timezone\":\"Europe/Berlin\",\"tasks\":[";
  const char* statuses[]={"empty","clockUnknown","notDue","open","done"};
  const char* repeats[]={"daily","every2","weekdays"};
  for(size_t i=0;i<TaskCount;++i) {
    if(i)o<<',';
    const auto& t=state.tasks[i];char clock[12];std::snprintf(clock,sizeof(clock),"%02u:%02u",unsigned(t.startMinute/60),unsigned(t.startMinute%60));
    o<<"{\"enabled\":"<<(t.enabled?"true":"false")<<",\"name\":"<<jsonString(t.name)<<",\"repeat\":"<<jsonString(repeats[int(t.repeat)])
     <<",\"time\":"<<jsonString(clock)<<",\"days\":"<<unsigned(t.weekdays)<<",\"anchor\":"<<jsonString(date(t.firstDay))
     <<",\"earlyDone\":"<<(t.earlyDone?"true":"false")<<",\"status\":"<<jsonString(statuses[int(e.status(i,time))])<<",\"next\":[";
    auto cursor=time;for(int k=0;k<3;++k){const auto d=e.nextDay(i,cursor);if(d==NoCycle)break;if(k)o<<',';
      o<<jsonString(date(d)+"T"+clock);cursor=civilDay(d);cursor.hour=t.startMinute/60;cursor.minute=t.startMinute%60;}
    o<<"]}";
  }
  return o.str()+"]}";
}
ApiReply SetupService::configure(const Form& f,const std::string& body,uint64_t now,bool save) {
  const auto id=field(f,"requestId");
  if(save&&(id.empty()||id.size()>64))return error(400,"Bitte die Vorschau erneut öffnen.");
  if(save&&id==lastId_){if(body!=lastBody_)return error(409,"Dieser Speicherversuch enthält andere Daten. Bitte erneut prüfen.");return {200,lastReply_};}
  if(field(f,"revision")!=configRevision(session_.engine.state))return error(409,"Die Aufgaben wurden inzwischen geändert. Bitte den aktuellen Stand neu laden.");
  if(field(f,"timezone")!="Europe/Berlin")return error(400,"Bitte Deutschland · Berlin als Zeitzone verwenden.");
  int64_t epoch=0;if(!parseUtc(field(f,"utc"),epoch))return error(400,"Bitte eine gültige Uhrzeit zwischen 2000 und 2037 wählen.");
  Clock clock;clock.set(epoch,now);const auto local=clock.local(now);
  if(!validCivil(local))return error(400,"Die Uhrzeit konnte nicht übernommen werden.");
  const auto today=dayNumber(local.year,local.month,local.day);
  const auto resetValue=field(f,"restartPeriods");if(resetValue!="0"&&resetValue!="1")return error(400,"Bitte die Vorschau erneut prüfen.");
  const bool restart=resetValue=="1";Engine next;std::vector<size_t> changedRows;size_t count=0;
  for(size_t i=0;i<TaskCount;++i) {
    const std::string p="t"+std::to_string(i)+"_";const auto enabled=field(f,p+"enabled");
    if(enabled!="0"&&enabled!="1")return error(400,"Bitte alle sechs Aufgabenplätze prüfen.");
    auto& t=next.state.tasks[i];const auto& old=session_.engine.state.tasks[i];
    if(enabled=="0"){if(old.enabled)changedRows.push_back(i+1);continue;}
    ++count;t.enabled=true;t.name=trimmed(field(f,p+"name"));
    if(!validTaskName(t.name))return error(400,"Aufgabe "+std::to_string(i+1)+": Bitte einen Namen mit höchstens 32 Zeichen und 63 UTF-8-Bytes eingeben.");
    const auto repeat=field(f,p+"repeat");
    if(repeat=="daily")t.repeat=Repeat::Daily;else if(repeat=="every2")t.repeat=Repeat::EveryTwoDays;
    else if(repeat=="weekdays")t.repeat=Repeat::Weekdays;else return error(400,"Bitte eine gültige Wiederholung wählen.");
    if(!minute(field(f,p+"time"),t.startMinute))return error(400,"Bitte eine gültige Rücksetzzeit wählen.");
    int days=127;if(t.repeat==Repeat::Weekdays&&(!number(field(f,p+"days"),days)||days<1||days>127))return error(400,"Bitte mindestens einen Wochentag wählen.");
    t.weekdays=uint8_t(days);t.firstDay=today;
    if(t.repeat==Repeat::EveryTwoDays) {
      const auto anchor=field(f,p+"anchor");int64_t anchorEpoch;
      if(anchor.size()!=10||!parseUtc(anchor+"T12:00:00Z",anchorEpoch))return error(400,"Bitte einen gültigen ersten Tag wählen.");
      t.firstDay=int32_t(anchorEpoch/86400);
    }
    const bool same=old.enabled&&old.repeat==t.repeat&&old.startMinute==t.startMinute&&
      (t.repeat!=Repeat::Weekdays||old.weekdays==t.weekdays)&&
      (t.repeat!=Repeat::EveryTwoDays||old.firstDay==t.firstDay);
    if(same&&!restart){t.firstDay=old.firstDay;t.cycle=old.cycle;t.done=old.done;t.earlyDone=old.earlyDone;}
    else changedRows.push_back(i+1);
  }
  if(!count)return error(400,"Bitte mindestens eine Aufgabe einrichten.");
  next.update(local);bool future=false;std::vector<size_t> cleared;
  for(size_t i=0;i<TaskCount;++i) {
    if(next.status(i,local)==Status::ClockUnknown)future=true;
    if(session_.engine.state.tasks[i].done&&!next.state.tasks[i].done)cleared.push_back(i+1);
  }
  auto list=[](const std::vector<size_t>& v){std::string s="[";for(auto n:v){if(s.size()>1)s+=',';s+=std::to_string(n);}return s+"]";};
  if(!save)return {200,"{\"ok\":true,\"requiresRestart\":"+std::string(future?"true":"false")+
    ",\"changedRows\":"+list(changedRows)+",\"clearedRows\":"+list(cleared)+",\"state\":"+stateJson(next.state,local)+"}"};
  if(future)return error(409,"Gespeicherte Durchläufe liegen nach der gewählten Uhrzeit. Bitte die Uhrzeit prüfen oder den Neustart der Durchläufe ausdrücklich bestätigen.");
  // RAM equality does not prove durability after a failed earlier write.
  // Duplicate save requests are acknowledged above, without writing again.
  if(!write_(next.state))return error(503,"Noch nicht gespeichert. Die bisherigen Aufgaben bleiben erhalten. Bitte erneut versuchen.");
  session_.engine.state=next.state;session_.clock.set(epoch,now);training_=trainingDone_=false;
  lastId_=id;lastBody_=body;
  lastReply_="{\"ok\":true,\"saved\":true,\"state\":"+stateJson(next.state,local)+"}";
  return {200,lastReply_};
}
ApiReply SetupService::handle(const std::string& method,const std::string& path,const std::string& body,const std::string& token,uint64_t now) {
  if(!active(now))return error(410,"Die Einrichtung ist beendet. Bitte am TikDo erneut öffnen.");
  if(method=="GET"&&path=="/api/network"&&networkApi)return networkApi(path,{},now);
  if(method=="GET"&&path=="/api/state")return {200,"{\"ok\":true,\"token\":"+jsonString(token_)+
    ",\"secondsLeft\":"+std::to_string((IdleMs-(now-touched_)+999)/1000)+
    ",\"training\":"+(training_?"true":"false")+",\"trainingDone\":"+(trainingDone_?"true":"false")+
    ",\"state\":"+stateJson(session_.engine.state,session_.clock.local(now))+"}"};
  if(method!="POST")return error(405,"Diese Aktion ist nicht verfügbar.");
  if(token.empty()||token!=token_)return error(403,"Die Sitzung ist nicht mehr gültig. Bitte die Seite neu öffnen.");
  Form form;if(!decodeForm(body,form))return error(400,"Die Eingaben konnten nicht gelesen werden.");
  touched_=now;
  if(path.rfind("/api/network/",0)==0&&networkApi)return networkApi(path,form,now);
  if(path=="/api/preview"||path=="/api/save")return configure(form,body,now,path=="/api/save");
  if(path=="/api/touch")return {200,"{\"ok\":true}"};
  if(path=="/api/training/start"){training_=true;trainingDone_=false;return {200,"{\"ok\":true}"};}
  if(path=="/api/training/stop"){training_=trainingDone_=false;return {200,"{\"ok\":true}"};}
  if(path=="/api/finish"){close();return {200,"{\"ok\":true}"};}
  return error(404,"Diese Aktion wurde nicht gefunden.");
}
} // namespace flipdo
