#include <FlipDoSetup.hpp>
#include <cstdlib>
#include <ctime>
#include <iostream>
#include <stdexcept>

using namespace flipdo;
static int checks=0;
static void check(bool value,const char* what){++checks;if(!value)throw std::runtime_error(what);}
static std::string encoded(const Form& f){
  std::string s;const char* h="0123456789ABCDEF";
  auto enc=[&](const std::string& v){std::string o;for(unsigned char c:v){o+='%';o+=h[c>>4];o+=h[c&15];}return o;};
  for(const auto& [k,v]:f){if(!s.empty())s+='&';s+=enc(k)+'='+enc(v);}return s;
}
static Form form(const Session& s){
  Form f{{"revision",configRevision(s.engine.state)},{"timezone","Europe/Berlin"},{"utc","2026-11-15T08:00:00Z"},{"restartPeriods","0"},{"requestId","save-1"}};
  for(int i=0;i<6;++i){const auto p="t"+std::to_string(i)+"_";f[p+"enabled"]=i==0?"1":"0";f[p+"name"]="Hasen füttern";f[p+"repeat"]="daily";f[p+"time"]="06:00";f[p+"days"]="127";f[p+"anchor"]="2026-11-15";}return f;
}
int main(){try{
  setenv("TZ",BerlinTZ,1);tzset();
  Form parsed;check(decodeForm("name=Hasen+f%C3%BCttern",parsed)&&parsed["name"]=="Hasen füttern","UTF8 form");
  check(!decodeForm("a=1&a=2",parsed),"duplicate fields");
  check(!decodeForm("a=%00",parsed),"NUL");check(!decodeForm("a=%GG",parsed),"bad escape");
  check(!decodeForm(std::string(8193,'a'),parsed),"body cap");
  check(validTaskName("Zähne putzen"),"umlauts");check(!validTaskName(std::string(33,'a')),"name cap");
  check(!validTaskName("bad\nname"),"control");check(!validTaskName("\xc0\xaf"),"overlong");check(!validTaskName("\xed\xa0\x80"),"surrogate");
  std::string wide;for(int i=0;i<32;++i)wide+="ü";check(!validTaskName(wide),"byte cap");
  check(jsonString("\"\\\n")=="\"\\\"\\\\\\u000a\"","JSON escaping");
  Session s;Snapshot durable;int writes=0;bool failWrite=false;
  SetupService setup(s,[&](const Snapshot& state){++writes;if(failWrite)return false;durable=state;return true;});setup.open("secret",0);
  auto call=[&](const std::string& path,const Form& f,uint64_t now=100){return setup.handle("POST",path,encoded(f),"secret",now);};
  auto f=form(s);
  check(setup.handle("POST","/api/save",encoded(f),"wrong",10).code==403&&writes==0,"token");
  check(setup.handle("GET","/api/save","","secret",10).code==405,"method");
  check(call("/api/preview",f).code==200&&!s.engine.configured()&&!s.clock.valid()&&writes==0,"preview has no mutation");
  failWrite=true;check(call("/api/save",f).code==503&&!s.engine.configured()&&!s.clock.valid(),"atomic failure");
  failWrite=false;check(call("/api/save",f).code==200&&s.clock.valid()&&encode(durable)==encode(s.engine.state),"save");
  s.engine.press(0,false,s.clock.local(100));const auto beforeRetry=writes;
  check(call("/api/save",f).code==200&&writes==beforeRetry&&s.engine.state.tasks[0].done,"lost ack retry");
  auto altered=f;altered["t0_name"]="Anderer Name";check(call("/api/save",altered).code==409,"id reused with changed data");
  f=form(s);f["requestId"]="rename";f["t0_name"]="Hasen versorgen";
  check(call("/api/save",f).code==200&&s.engine.state.tasks[0].done,"rename preserves done");
  f["requestId"]="stale";check(call("/api/save",f).code==409,"stale draft");
  f=form(s);f["requestId"]="invalid";f["t0_repeat"]="weekdays";f["t0_days"]="0";auto before=encode(s.engine.state);
  check(call("/api/save",f).code==400&&encode(s.engine.state)==before,"invalid weekdays atomic");
  f=form(s);f["requestId"]="empty";f["t0_enabled"]="0";check(call("/api/save",f).code==400,"minimum one task");
  f=form(s);f["requestId"]="gaps";f["t2_enabled"]="1";f["t2_name"]="Lesen";
  check(call("/api/save",f).code==200&&!s.engine.state.tasks[1].enabled&&s.engine.state.tasks[2].name=="Lesen","fixed empty row");
  f=form(s);f["requestId"]="schedule";f["t0_time"]="07:00";
  check(call("/api/save",f).code==200&&!s.engine.state.tasks[0].done,"schedule clears done");
  before=encode(s.engine.state);check(call("/api/training/start",{}).code==200,"training starts");
  check(setup.trainingButton(0,false)&&setup.handle("GET","/api/state","","",100).body.find("\"trainingDone\":true")!=std::string::npos,"training press");
  check(setup.trainingButton(0,true)&&setup.trainingButton(4,false)&&encode(s.engine.state)==before,"training isolated");
  check(call("/api/training/stop",{}).code==200&&!setup.trainingButton(0,false),"training ends");
  int64_t epoch;parseUtc("2026-11-16T08:00:00Z",epoch);s.clock.set(epoch,100);s.engine.update(s.clock.local(100));s.engine.press(0,false,s.clock.local(100));
  f=form(s);f["requestId"]="past";f["t0_time"]="07:00";
  check(call("/api/preview",f).body.find("\"requiresRestart\":true")!=std::string::npos,"future cycles preview");
  check(call("/api/save",f).code==409&&s.engine.state.tasks[0].done,"future cycles protected");
  f["restartPeriods"]="1";check(call("/api/save",f).code==200&&!s.engine.state.tasks[0].done,"explicit restart");
  s.engine.press(0,false,s.clock.local(100));const auto resetWrites=writes;
  check(call("/api/save",f).code==200&&s.engine.state.tasks[0].done&&writes==resetWrites,"restart retry does not clear again");
  f=form(s);f["t0_repeat"]="every2";f["t0_anchor"]="2027-04-01";
  check(call("/api/preview",f).body.find("2027-04-01T06:00")!=std::string::npos,"far future anchor");
  // A new save intent must acknowledge storage even when the data matches RAM.
  f=form(s);f["t0_time"]="07:00";f["requestId"]="unchanged";failWrite=true;
  check(call("/api/save",f).code==503,"unchanged RAM not durability proof");failWrite=false;
  // Editing a name must preserve an early confirmation and must not report a time conflict.
  f=form(s);f["requestId"]="early-schedule";f["t0_repeat"]="every2";f["t0_anchor"]="2026-11-16";
  check(call("/api/save",f).code==200,"future schedule saved");
  const auto revision=configRevision(s.engine.state);
  check(s.engine.press(0,false,s.clock.local(100)),"early confirmation in setup session");
  check(configRevision(s.engine.state)==revision,"early mark does not change configuration revision");
  check(setup.handle("GET","/api/state","","",100).body.find("\"earlyDone\":true")!=std::string::npos,"API exposes early mark for preview undo");
  f=form(s);f["requestId"]="early-rename";f["t0_repeat"]="every2";f["t0_anchor"]="2026-11-16";f["t0_name"]="Vorbereitete Aufgabe";
  check(call("/api/preview",f).body.find("\"requiresRestart\":false")!=std::string::npos,"planned future mark is not a clock conflict");
  check(call("/api/save",f).code==200&&durable.tasks[0].earlyDone&&durable.tasks[0].done,"rename persists early mark");
  const auto preserved=encode(s.engine.state);f["requestId"]="early-repeat";f["revision"]=configRevision(s.engine.state);failWrite=true;
  check(call("/api/save",f).code==503&&encode(s.engine.state)==preserved,"failed save retains early mark");failWrite=false;
  f["requestId"]="early-change";f["t0_anchor"]="2026-11-18";
  check(call("/api/save",f).code==200&&!durable.tasks[0].earlyDone&&!durable.tasks[0].done,"changed schedule discards old early mark");
  setup.open("new",2000);check(call("/api/touch",{},2000).code==403,"new session invalidates token");
  check(setup.handle("GET","/api/state","","",601999).code==200,"active before idle limit");
  check(setup.handle("GET","/api/state","","",602000).code==410,"polling does not extend idle");
  setup.open("secret",700000);check(call("/api/training/start",{},700000).code==200,"reopened");
  check(call("/api/finish",{},700001).code==200&&!setup.active(700001)&&!setup.training(),"finish closes training and session");
  std::cout<<checks<<" setup checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<" checks: "<<e.what()<<'\n';return 1;}}
