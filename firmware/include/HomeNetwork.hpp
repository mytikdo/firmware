#pragma once
#include <FlipDoNetwork.hpp>
#include <Preferences.h>

class HomeNetwork : public flipdo::NetworkPort {
 public:
  bool radioIdle() const;
  bool load(flipdo::NetworkCredentials& c);
  void setPortal(bool active);
  bool connect(const flipdo::NetworkCredentials& c) override;
  void disconnect() override;
  bool connected() const override;
  bool store(const flipdo::NetworkCredentials& c) override;
  bool startScan() override;
  int pollScan(std::vector<flipdo::NetworkInfo>& out) override;
  void stopScan() override;
  int64_t takeTime() override;
 private:
  Preferences prefs_;
  std::string expectedSsid_;
  bool ready_=false,portal_=false,wanted_=false,scanning_=false,ntp_=false;
  void mode();
};
