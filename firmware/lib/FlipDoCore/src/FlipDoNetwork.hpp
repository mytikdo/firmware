#pragma once
#include "FlipDoSetup.hpp"
#include <algorithm>

namespace flipdo {
struct NetworkCredentials { std::string ssid,password; };
bool validNetworkCredentials(const NetworkCredentials& c);
std::vector<uint8_t> encodeNetwork(const NetworkCredentials& c);
bool decodeNetwork(const std::vector<uint8_t>& bytes,NetworkCredentials& out);
struct NetworkInfo { std::string ssid; int rssi=-100; bool open=false,supported=true; };
class NetworkPort {
 public:
  virtual ~NetworkPort()=default;
  virtual bool connect(const NetworkCredentials& c)=0;
  virtual void disconnect()=0;
  virtual bool connected() const=0;
  virtual bool store(const NetworkCredentials& c)=0;
  virtual bool startScan()=0;
  virtual int pollScan(std::vector<NetworkInfo>& out)=0; // -1 running, -2 failed
  virtual void stopScan()=0;
  virtual int64_t takeTime()=0; // Fresh SNTP event only, never a saved timestamp
};
// Successful sync: piggyback after 1 h, mandatory attempt after 3 h.
constexpr uint32_t ntpOpportunityMs=3600000u;
constexpr uint32_t ntpPeriodMs=10800000u;
struct NetworkDiagnostics {
  int64_t epoch, deltaMs;
  uint32_t ageMs, count;
  uint8_t priorClock;
};
class NetworkService {
 public:
  NetworkService(Session& session,NetworkPort& port,bool dutyCycle=false):session_(session),port_(port),dutyCycle_(dutyCycle){}
  void begin(const NetworkCredentials& stored,uint64_t now,bool storageValid=true,uint32_t resumeDelayMs=0,
             uint32_t resumeOpportunityMs=UINT32_MAX, NetworkDiagnostics diagnostics={});
  NetworkDiagnostics diagnostics(uint64_t now) const;
  // Only shortens a standby deadline; does not start radio in this call.
  uint32_t opportunityBudgetMs(uint64_t now) const;
  bool requestOpportunity(uint64_t now,bool manual=false);
  bool syncWindowActive(uint64_t now) const;
  uint32_t syncSequence() const {return syncSequence_;}
  int64_t syncDeltaMs() const {return syncDeltaMs_;}
  bool syncHadClock() const {return syncHadClock_;}
  void loop(uint64_t now,bool portalActive=false);
  void endSetup(uint64_t now);
  ApiReply handle(const std::string& path,const Form& form,uint64_t now);
  std::string status(uint64_t now) const;
  uint32_t sleepBudgetMs(uint64_t now) const {
    if(pending_ || scanning_ || online_) return 0;
    if(state_=="offline" || state_=="error") return 60000;
    if(state_!="standby" || now>=retryAt_) return 0;
    return uint32_t(std::min<uint64_t>(60000,retryAt_-now));
  }
  uint32_t deepSleepBudgetMs(uint64_t now) const {
    if(pending_ || scanning_ || online_) return 0;
    if(state_=="offline" || state_=="error") return UINT32_MAX;
    if(state_!="standby" || now>=retryAt_) return 0;
    return uint32_t(std::min<uint64_t>(UINT32_MAX,retryAt_-now));
  }
 private:
  Session& session_; NetworkPort& port_;
  NetworkCredentials saved_,target_;
  bool pending_=false,scanning_=false,online_=false;
  bool dutyCycle_=false,syncedThisAttempt_=false;
  uint64_t started_=0,retryAt_=0,scanAt_=0,syncAt_=0,opportunityAt_=0;
  uint32_t syncSequence_=0, syncCount_=0, syncAgeBase_=0;
  int64_t syncDeltaMs_=0;
  bool syncHadClock_=false;
  int64_t lastEpoch_=0;
  std::string state_="offline",error_;
  std::vector<NetworkInfo> networks_;
  void start(const NetworkCredentials& c,uint64_t now,bool candidate);
  void cancel(uint64_t now);
  void stopScan();
  void standby(uint64_t now,bool synced);
};
} // namespace flipdo
