#include "FlipDoNetwork.hpp"
#include <algorithm>

namespace flipdo {
static ApiReply netError(int code,const char* message){return {code,"{\"ok\":false,\"error\":"+jsonString(message)+"}"};}
static std::string field(const Form& f,const char* key){const auto i=f.find(key);return i==f.end()?"":i->second;}
static bool same(const NetworkCredentials& a,const NetworkCredentials& b){return a.ssid==b.ssid&&a.password==b.password;}
bool validNetworkCredentials(const NetworkCredentials& c){
  if(c.ssid.empty())return c.password.empty();
  if(c.ssid.size()>32||!validTaskName(c.ssid))return false;
  if(c.password.empty())return true;
  if(c.password.size()==64)return std::all_of(c.password.begin(),c.password.end(),[](unsigned char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F');});
  return c.password.size()>=8&&c.password.size()<=63&&std::all_of(c.password.begin(),c.password.end(),[](unsigned char c){return c>=32&&c<=126;});
}
std::vector<uint8_t> encodeNetwork(const NetworkCredentials& c){
  if(!validNetworkCredentials(c))return {};
  std::vector<uint8_t> b={'N','1',uint8_t(c.ssid.size()),uint8_t(c.password.size())};
  b.insert(b.end(),c.ssid.begin(),c.ssid.end());b.insert(b.end(),c.password.begin(),c.password.end());return b;
}
bool decodeNetwork(const std::vector<uint8_t>& b,NetworkCredentials& out){
  if(b.size()<4||b[0]!='N'||b[1]!='1'||b.size()!=size_t(4+b[2]+b[3]))return false;
  NetworkCredentials c{std::string(b.begin()+4,b.begin()+4+b[2]),std::string(b.begin()+4+b[2],b.end())};
  if(!validNetworkCredentials(c))return false;
  out=std::move(c);return true;
}
void NetworkService::stopScan(){if(scanning_)port_.stopScan();scanning_=false;}
void NetworkService::start(const NetworkCredentials& c,uint64_t now,bool candidate){
  stopScan();port_.disconnect();online_=false;target_=c;pending_=candidate;started_=now;state_="connecting";syncedThisAttempt_=false;
  if(!port_.connect(c)){port_.disconnect();pending_=false;target_={};state_=saved_.ssid.empty()?"error":"retry";retryAt_=now+60000;error_="Verbindung konnte nicht gestartet werden. Bitte erneut versuchen.";}
}
void NetworkService::begin(const NetworkCredentials& stored,uint64_t now,bool storageValid,uint32_t resumeDelayMs,uint32_t resumeOpportunityMs,NetworkDiagnostics diagnostics){
  if(!storageValid||!validNetworkCredentials(stored)){error_="Gespeicherte WLAN-Daten sind nicht lesbar. Bitte die Verbindung neu einrichten.";state_="error";return;}
  saved_=stored;
  if(!saved_.ssid.empty()) {
    if(dutyCycle_ && resumeDelayMs) {state_="standby";retryAt_=now+resumeDelayMs;
      opportunityAt_=now+std::min(resumeDelayMs,resumeOpportunityMs);
      if(diagnostics.epoch>=946684800LL && diagnostics.epoch<=2145916799LL && diagnostics.priorClock<=1){
        lastEpoch_=diagnostics.epoch;syncDeltaMs_=diagnostics.deltaMs;syncHadClock_=diagnostics.priorClock!=0;
        syncAgeBase_=diagnostics.ageMs;syncAt_=now;syncCount_=diagnostics.count;
      }
    }
    else start(saved_,now,false);
  }
}
void NetworkService::cancel(uint64_t now){
  if(!pending_)return;
  port_.disconnect();pending_=online_=false;target_={};
  if(!saved_.ssid.empty())start(saved_,now,false);else state_="offline";
}
void NetworkService::endSetup(uint64_t now){stopScan();cancel(now);}
// Outside setup: one bounded connection/NTP window, then radio off.
// A successful sync schedules the next window in 3 hours; failures are
// retried in 15 minutes without a valid clock, otherwise in one hour.
void NetworkService::standby(uint64_t now,bool synced){
  stopScan();port_.disconnect();online_=false;pending_=false;target_={};
  state_=saved_.ssid.empty()?"offline":"standby";
  retryAt_=synced?syncAt_+ntpPeriodMs:now+(session_.clock.valid()?3600000ULL:900000ULL);
  // Failure backoff is also an opportunity barrier; repeated gestures cannot bypass it.
  opportunityAt_=synced?syncAt_+ntpOpportunityMs:retryAt_;
}
uint32_t NetworkService::opportunityBudgetMs(uint64_t now) const {
  if(!dutyCycle_ || state_!="standby" || saved_.ssid.empty() || pending_ || scanning_)return UINT32_MAX;
  return now>=opportunityAt_?0:uint32_t(std::min<uint64_t>(UINT32_MAX,opportunityAt_-now));
}
bool NetworkService::requestOpportunity(uint64_t now,bool manual){
  if(!dutyCycle_ || state_!="standby" || saved_.ssid.empty() || pending_ || scanning_)return false;
  if(!manual && opportunityBudgetMs(now)!=0)return false;
  retryAt_=now;return true;
}
bool NetworkService::syncWindowActive(uint64_t now) const {
  return dutyCycle_ && !saved_.ssid.empty() && (state_=="connecting" || state_=="connected" ||
      (state_=="standby" && now>=retryAt_));
}
void NetworkService::loop(uint64_t now,bool portalActive){
  if(dutyCycle_ && state_=="standby"){
    if(portalActive || now>=retryAt_)start(saved_,now,false);
    else return;
  }
  if(dutyCycle_ && !portalActive && !pending_ && !scanning_ && state_=="retry"){
    standby(now,false);return;
  }
  if(scanning_){
    std::vector<NetworkInfo> found;const int result=port_.pollScan(found);
    if(result>=0){networks_=std::move(found);stopScan();}
    else if(result==-2||now-scanAt_>=15000){stopScan();error_="WLAN-Suche fehlgeschlagen. Du kannst den Netzwerknamen auch eingeben.";}
  }
  if(state_=="connecting"){
    if(port_.connected()){
      if(pending_&&!port_.store(target_)){
        error_="Verbindung geprüft, aber WLAN-Daten nicht gespeichert. Bitte erneut versuchen.";
        cancel(now);return;
      }
      if(pending_)saved_=target_;
      target_={};pending_=false;online_=true;state_="connected";
    }else if(now-started_>=30000){
      error_="Keine Verbindung. Bitte Passwort, Netzwerknamen und 2,4-GHz-WLAN prüfen.";
      if(pending_)cancel(now);
      else{port_.disconnect();state_="retry";retryAt_=now+60000;}
      return;
    }
  }else if(online_&&!port_.connected()){
    online_=false;state_="retry";retryAt_=now+60000;
  }else if(state_=="retry"&&!scanning_&&now>=retryAt_&&!saved_.ssid.empty())start(saved_,now,false);
  const int64_t epoch=port_.takeTime();
  if(online_&&epoch>=946684800LL&&epoch<=2145916799LL){
    syncHadClock_=session_.clock.valid();
    syncDeltaMs_=syncHadClock_?epoch*1000-session_.clock.utcMillis(now):0;
    session_.clock.set(epoch,now,true);lastEpoch_=epoch;syncAt_=now;syncAgeBase_=0;syncedThisAttempt_=true;++syncSequence_;++syncCount_;
  }
  if(dutyCycle_ && !portalActive && !pending_ && !scanning_){
    if(state_=="connected" && syncedThisAttempt_)standby(now,true);
    else if(state_=="retry" || ((state_=="connected" || state_=="connecting") && now-started_>=60000ULL))standby(now,false);
  }
}
NetworkDiagnostics NetworkService::diagnostics(uint64_t now) const {
  return {lastEpoch_,syncDeltaMs_,lastEpoch_?uint32_t(std::min<uint64_t>(UINT32_MAX,uint64_t(syncAgeBase_)+(now>=syncAt_?now-syncAt_:0))):0u,syncCount_,uint8_t(syncHadClock_)};
}
std::string NetworkService::status(uint64_t now) const{
  std::string s="{\"ok\":true,\"supported\":true,\"configured\":"+std::string(saved_.ssid.empty()?"false":"true")+
    ",\"state\":"+jsonString(state_)+",\"ssid\":"+jsonString(pending_?target_.ssid:saved_.ssid)+
    ",\"savedSsid\":"+jsonString(saved_.ssid)+",\"pending\":"+(pending_?"true":"false")+
    ",\"scanning\":"+(scanning_?"true":"false")+",\"error\":"+jsonString(error_)+
    ",\"lastSyncUtc\":"+std::to_string(lastEpoch_)+",\"syncAgeSeconds\":"+std::to_string(diagnostics(now).ageMs/1000)+",\"syncDeltaMs\":"+std::to_string(syncDeltaMs_)+",\"syncHadClock\":"+(syncHadClock_?"true":"false")+
    ",\"syncCount\":"+std::to_string(syncCount_)+",\"opportunityInMs\":"+std::to_string(opportunityBudgetMs(now))+",\"networks\":[";
  for(size_t i=0;i<networks_.size();++i){const auto& n=networks_[i];if(i)s+=',';s+="{\"ssid\":"+jsonString(n.ssid)+",\"rssi\":"+std::to_string(n.rssi)+",\"open\":"+(n.open?"true":"false")+",\"supported\":"+(n.supported?"true":"false")+"}";}
  return s+"]}";
}
ApiReply NetworkService::handle(const std::string& path,const Form& f,uint64_t now){
  if(path=="/api/network")return {200,status(now)};
  if(path=="/api/network/scan"){
    if(state_=="connecting")return netError(409,"Bitte den laufenden Verbindungsversuch abwarten oder abbrechen.");
    if(!scanning_){error_.clear();networks_.clear();if(!port_.startScan())return netError(503,"WLAN-Suche konnte nicht gestartet werden.");scanning_=true;scanAt_=now;}
  }else if(path=="/api/network/connect"){
    NetworkCredentials c{field(f,"ssid"),field(f,"password")};
    if(c.ssid.empty()||!validNetworkCredentials(c))return netError(400,"Netzwerkname: maximal 32 UTF-8-Bytes. Passwort: 8–63 druckbare ASCII-Zeichen oder 64 Hex-Zeichen.");
    if(c.password.empty()&&field(f,"open")!="1")return netError(400,"Bitte das Passwort eingeben oder ein offenes Heimnetz ausdrücklich wählen.");
    if((pending_&&same(c,target_))||(online_&&same(c,saved_)))return {200,status(now)};
    error_.clear();start(c,now,true);
  }else if(path=="/api/network/cancel"){error_.clear();cancel(now);stopScan();}
  else if(path=="/api/network/forget"){
    if(!port_.store({}))return netError(503,"WLAN-Daten konnten nicht entfernt werden. Die bisherige Verbindung bleibt erhalten.");
    stopScan();port_.disconnect();saved_=target_={};pending_=online_=false;state_="offline";error_.clear();
  }else return netError(404,"Diese Netzwerkaktion ist nicht verfügbar.");
  return {200,status(now)};
}
} // namespace flipdo
