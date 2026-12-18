#pragma once
#include <FlipDoSetup.hpp>
#include <WebServer.h>
#include <DNSServer.h>
#include "HomeNetwork.hpp"
#include "TikDoSetupKey.hpp"

class SetupPortal {
 public:
  SetupPortal(flipdo::SetupService& service,HomeNetwork& radio,flipdo::NetworkService& network):service_(service),radio_(radio),network_(network){}
  bool start(uint64_t now);
  void stop();
  void loop(uint64_t now);
  bool running() const { return running_; }
  const tikdo::SetupKey& displayKey() const { return key_; }
 private:
  tikdo::SetupKey key_{};
  flipdo::SetupService& service_;
  HomeNetwork& radio_;
  flipdo::NetworkService& network_;
  WebServer server_{80};
  DNSServer dns_;
  bool running_=false,handlers_=false;
  uint64_t closingAt_=0;
  void request();
  void headers();
  void json(int code,const std::string& body);
};
