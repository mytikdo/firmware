#pragma once
#include <FlipDoNetwork.hpp>
#include <ctime>

// Only UI simulation. No host WiFi changes, network requests or credential file.
class DemoNetwork : public flipdo::NetworkPort {
 public:
  bool online=false,timePending=false;
  bool connect(const flipdo::NetworkCredentials& c) override{
    online=(c.ssid=="Demo Zuhause"||c.ssid=="Demo ohne Internet")&&c.password=="flipdo-demo";
    timePending=online&&c.ssid=="Demo Zuhause";return true;
  }
  void disconnect() override{online=timePending=false;}
  bool connected() const override{return online;}
  bool store(const flipdo::NetworkCredentials&) override{return true;}
  bool startScan() override{return true;}
  int pollScan(std::vector<flipdo::NetworkInfo>& out) override{out={{"Demo Zuhause",-42,false,true},{"Demo ohne Internet",-65,false,true}};return int(out.size());}
  void stopScan() override{}
  int64_t takeTime() override{if(!timePending)return 0;timePending=false;return std::time(nullptr);}
};
