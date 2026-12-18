#include <FlipDoNetwork.hpp>
#include <iostream>
#include <stdexcept>
#include <cstdlib>
#include <ctime>
using namespace flipdo;
static int checks=0;
static void check(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
class FakePort : public NetworkPort {
 public:
  bool online=false,failStore=false,failConnect=false,scan=false;
  int connections=0,writes=0,scanResult=-1;int64_t epoch=0;
  NetworkCredentials stored,current;
  bool connect(const NetworkCredentials& c) override{++connections;current=c;return !failConnect;}
  void disconnect() override{online=false;epoch=0;current={};}
  bool connected() const override{return online;}
  bool store(const NetworkCredentials& c) override{++writes;if(failStore)return false;stored=c;return true;}
  bool startScan() override{scan=true;return true;}
  int pollScan(std::vector<NetworkInfo>& out) override{if(scanResult>=0)out={{"Haus",-42,false,true}};return scanResult;}
  void stopScan() override{scan=false;}
  int64_t takeTime() override{auto value=epoch;epoch=0;return value;}
};
int main(){try{
  setenv("TZ",BerlinTZ,1);tzset();
  const NetworkCredentials home{"Zuhause","password1"},other{"Anderes Netz","password2"};
  check(validNetworkCredentials(home),"valid credentials");check(validNetworkCredentials({"Offen",""}),"open network");
  check(!validNetworkCredentials({std::string(33,'s'),"password1"}),"SSID cap");
  check(!validNetworkCredentials({"SSID","short"}),"short password");
  check(!validNetworkCredentials({"SSID","password\n"}),"control in password");
  check(!validNetworkCredentials({"SSID","passwört"}),"ASCII WPA passphrase");
  check(validNetworkCredentials({"SSID",std::string(64,'a')}),"hex PSK");
  check(!validNetworkCredentials({"SSID",std::string(64,'z')}),"nonhex PSK");
  check(!validNetworkCredentials({"","password1"}),"no SSID");
  NetworkCredentials decoded;check(decodeNetwork(encodeNetwork(home),decoded)&&decoded.password==home.password,"storage roundtrip");
  auto corrupt=encodeNetwork(home);corrupt.pop_back();check(!decodeNetwork(corrupt,decoded)&&decoded.ssid==home.ssid,"atomic decode");
  check(decodeNetwork(encodeNetwork({}),decoded)&&decoded.ssid.empty(),"offline tombstone");
  Session s;FakePort port;NetworkService net(s,port);net.begin({},0);
  auto call=[&](const std::string& path,const Form& f,uint64_t now){return net.handle("/api/network"+path,f,now);};
  check(!s.clock.valid()&&port.connections==0,"offline boot has no invented time");
  check(call("/connect",{{"ssid","Offen"}},0).code==400,"open home explicit");
  check(call("/connect",{{"ssid",home.ssid},{"password",home.password}},10).code==200&&port.writes==0,"pending not stored");
  call("/connect",{{"ssid",home.ssid},{"password",home.password}},20);
  check(port.connections==1,"duplicate pending request");
  check(call("/scan",{},20).code==409,"no scan during join");
  net.loop(30009);check(port.current.ssid==home.ssid,"30 second boundary");
  net.loop(30010);check(port.writes==0&&port.current.ssid.empty(),"failed candidate discarded");
  call("/connect",{{"ssid",home.ssid},{"password",home.password}},40000);port.online=true;
  net.loop(40001);check(port.writes==1&&port.stored.ssid==home.ssid,"store after successful join");
  check(!s.clock.valid(),"WiFi alone is not time");
  check(net.status(40001).find(home.password)==std::string::npos,"no password in status");
  call("/connect",{{"ssid",home.ssid},{"password",home.password}},40002);
  check(port.writes==1&&port.connections==2,"saved retry idempotent");
  int64_t nowEpoch;parseUtc("2026-11-15T08:00:00Z",nowEpoch);port.epoch=nowEpoch;net.loop(40003);
  check(s.clock.valid()&&s.clock.local(40003).hour==9,"fresh NTP Berlin time");
  port.epoch=1;net.loop(40004);check(s.clock.local(40004).hour==9,"reject implausible NTP");
  net.endSetup(40005);check(port.online,"closing portal preserves saved STA");
  port.online=false;net.loop(40006);check(s.clock.valid(),"outage keeps running clock");
  const auto attempts=port.connections;net.loop(100005);check(port.connections==attempts,"no retry storm");
  net.loop(100006);check(port.connections==attempts+1&&port.current.ssid==home.ssid,"retry saved network");
  port.online=true;net.loop(100007);
  call("/connect",{{"ssid",other.ssid},{"password",other.password}},110000);net.loop(140000);
  check(port.stored.ssid==home.ssid&&port.current.ssid==home.ssid,"failed edit restores old network");
  port.online=true;net.loop(140001);
  call("/connect",{{"ssid",other.ssid},{"password",other.password}},150000);port.failStore=true;port.online=true;net.loop(150001);
  check(port.stored.ssid==home.ssid&&port.current.ssid==home.ssid,"storage failure rollback");
  port.online=true;net.loop(150002);
  check(call("/forget",{},150003).code==503&&port.online,"failed deletion preserves connection");port.failStore=false;
  check(call("/forget",{},150004).code==200&&!port.online&&port.stored.ssid.empty()&&s.clock.valid(),"forget keeps tasks and running clock");
  call("/scan",{},160000);net.loop(174999);check(port.scan,"async scan");net.loop(175000);check(!port.scan,"scan timeout");
  port.scanResult=1;call("/scan",{},180000);net.loop(180001);
  check(net.status(180001).find("Haus")!=std::string::npos&&!port.scan,"scan results");
  call("/connect",{{"ssid",home.ssid},{"password",home.password}},190000);net.endSetup(190001);
  check(port.current.ssid.empty()&&port.stored.ssid.empty(),"end cancels unconfirmed candidate");
  Session reboot;FakePort restored;NetworkService rebootNet(reboot,restored);rebootNet.begin(home,0);
  check(restored.current.ssid==home.ssid&&!reboot.clock.valid(),"boot autojoin but no stale time");
  // NTP moving backwards preserves confirmations and reports a clock conflict.
  reboot.clock.set(nowEpoch+86400,0);reboot.engine.demo(reboot.clock.local(0));reboot.engine.press(0,false,reboot.clock.local(0));
  restored.online=true;restored.epoch=nowEpoch;rebootNet.loop(10);reboot.tick(10);
  check(reboot.engine.state.tasks[0].done&&reboot.engine.status(0,reboot.clock.local(10))==Status::ClockUnknown,"backward NTP never silently clears done");
  restored.epoch=nowEpoch+2*86400;rebootNet.loop(20);reboot.tick(20);
  check(!reboot.engine.state.tasks[0].done,"forward NTP starts due period");
  SetupService setup(s,[](const Snapshot&){return true;});setup.networkApi=[&](const std::string& p,const Form& f,uint64_t n){return net.handle(p,f,n);};setup.open("token",200000);
  check(setup.handle("POST","/api/network/forget","","wrong",200001).code==403,"network routes need token");
  check(setup.handle("GET","/api/network","","",799999).code==200,"status before expiry");
  check(setup.handle("GET","/api/network","","",800000).code==410,"network polling never extends setup");
  FakePort failed;failed.failConnect=true;Session clean;NetworkService failing(clean,failed);failing.begin({},0);
  failing.handle("/api/network/connect",{{"ssid",home.ssid},{"password",home.password}},1);
  check(failed.current.ssid.empty()&&failed.writes==0,"immediate join failure disconnects radio");
  // R1: duty cycle is opt-in for the hardware application, not the native simulator.
  Session energy;FakePort radio;NetworkService duty(energy,radio,true);
  duty.begin(home,0);check(radio.connections==1,"R1 boot attempts NTP");
  check(duty.sleepBudgetMs(0)==0,"R2 no sleep during connection");
  radio.online=true;duty.loop(100);check(radio.online,"R1 waits for actual NTP");
  radio.epoch=nowEpoch;duty.loop(200);
  check(energy.clock.valid()&&!radio.online&&radio.current.ssid.empty(),"R1 successful sync turns radio off");
  check(duty.status(200).find("standby")!=std::string::npos,"R1 reports standby");
  check(duty.sleepBudgetMs(200)==60000,"R2 standby budget capped");
  check(duty.sleepBudgetMs(10800199)==1,"R2 next network deadline");
  check(duty.sleepBudgetMs(10800200)==0,"R2 due network blocks sleep");
  duty.loop(10800199);check(radio.connections==1,"R1 sleeps until 3 hours");
  duty.loop(10800200);check(radio.connections==2,"R1 periodic resync");
  radio.online=true;duty.loop(10800300);duty.loop(10860200);
  check(!radio.online&&energy.clock.valid(),"R1 bounds connected no-NTP window and retains time");
  duty.loop(14460199);check(radio.connections==2,"R1 valid clock failure backoff");
  duty.loop(14460200);check(radio.connections==3,"R1 retries after one hour");
  radio.online=true;radio.epoch=nowEpoch+14460;duty.loop(14460300,true);
  check(radio.online,"R1 portal keeps station available after NTP");
  duty.loop(14460301,false);check(!radio.online,"R1 portal close releases radio");
  duty.loop(14460400,true);check(radio.connections==4,"R1 opening portal interrupts standby");
  radio.online=true;duty.loop(14460500,true);
  check(radio.online,"R1 setup station stays connected");
  duty.handle("/api/network/forget",{},14460501);duty.loop(14460502,false);
  check(radio.current.ssid.empty()&&energy.clock.valid(),"R1 forget preserves clock");
  duty.loop(999999999);check(radio.connections==4,"R1 forgotten network stays off");
  Session invalid;FakePort absent;NetworkService backoff(invalid,absent,true);
  backoff.begin(home,0);backoff.loop(30000);backoff.loop(30001);
  check(absent.connections==1&&!invalid.clock.valid(),"R1 missing AP goes to standby");
  backoff.loop(930000);check(absent.connections==1,"R1 invalid time backoff");
  backoff.loop(930001);check(absent.connections==2,"R1 invalid clock retry after 15 min");
  Session noConfig;FakePort unused;NetworkService noWifi(noConfig,unused,true);
  noWifi.begin({},0);noWifi.loop(100000000);check(unused.connections==0,"R1 no credentials no radio start");
  check(noWifi.sleepBudgetMs(100000000)==60000,"R2 offline budget");
  check(noWifi.deepSleepBudgetMs(100000000)==UINT32_MAX,"R4.4 offline no network deadline");
  Session wake; FakePort wakeRadio; NetworkService resumed(wake,wakeRadio,true);
  resumed.begin(home,20,true,3600000);
  check(wakeRadio.connections==0 && resumed.deepSleepBudgetMs(20)==3600000,"R4.4 resume does not join WLAN");
  resumed.loop(3600019);check(wakeRadio.connections==0,"R4.4 no early NTP");
  resumed.loop(3600020);check(wakeRadio.connections==1,"R4.4 deadline joins once");
  Session opportunities;FakePort opportunisticRadio;NetworkService opportunistic(opportunities,opportunisticRadio,true);
  opportunistic.begin(home,0);opportunisticRadio.online=true;opportunisticRadio.epoch=nowEpoch;opportunistic.loop(100);
  check(opportunistic.opportunityBudgetMs(100)==ntpOpportunityMs,"R4.5a opportunity after one hour");
  check(!opportunistic.requestOpportunity(3600099),"R4.5a no early opportunity");
  check(opportunistic.requestOpportunity(3600100)&&opportunisticRadio.connections==1,"R4.5a request does not start radio");
  opportunistic.loop(3600100);check(opportunisticRadio.connections==2,"R4.5a next loop starts radio");
  opportunistic.loop(3630100);opportunistic.loop(3630101);
  check(!opportunistic.requestOpportunity(3630102)&&opportunistic.opportunityBudgetMs(3630101)==3600000,"R4.5a failure blocks opportunistic retries");
  Session ret;FakePort retRadio;NetworkService retained(ret,retRadio,true);
  ret.clock.set(nowEpoch,0);retained.begin(home,10,true,7200000,1234);
  check(retained.opportunityBudgetMs(10)==1234&&!retained.requestOpportunity(1243),"R4.5a restore opportunity independent of periodic deadline");
  check(retained.requestOpportunity(1244),"R4.5a restored opportunity eligible");
  retained.loop(1244);retRadio.online=true;retRadio.epoch=nowEpoch+10;retained.loop(2000);
  check(retained.syncHadClock()&&retained.syncDeltaMs()==8000&&retained.syncSequence()==1,"R4.5a signed time correction diagnostic");
  check(retained.opportunityBudgetMs(2000)==ntpOpportunityMs,"R4.5a new successful sync resets opportunity");
  auto diag=retained.diagnostics(3000);
  check(diag.epoch==nowEpoch+10 && diag.ageMs==1000 && diag.count==1,"R4.5a diagnostic age and count");
  diag.ageMs+=3600000;
  FakePort diagRadio;NetworkService diagResume(ret,diagRadio,true);
  diagResume.begin(home,20,true,3600000,0,diag);
  check(diagResume.diagnostics(1020).ageMs==3602000 && diagResume.diagnostics(1020).deltaMs==8000 && diagResume.diagnostics(1020).count==1,"R4.5a diagnostics survive wake");
  check(diagResume.status(1020).find("\"syncCount\":1")!=std::string::npos,"R4.5a retained diagnostic JSON");
  std::cout<<checks<<" network checks passed\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<": "<<e.what()<<'\n';return 1;}}
