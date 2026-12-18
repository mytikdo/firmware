#pragma once
#include "FlipDoCore.hpp"
#include <functional>
#include <map>

namespace flipdo {
using Form = std::map<std::string,std::string>;
bool decodeForm(const std::string& body, Form& out);
std::string jsonString(const std::string& value);
std::string configRevision(const Snapshot& state);
bool validTaskName(const std::string& name);
struct ApiReply { int code=200; std::string body; };

// Same application service on the device and in the local browser test server.
// Only the persistence callback and HTTP transport differ.
class SetupService {
 public:
  static constexpr uint64_t IdleMs=600000;
  SetupService(Session& session,std::function<bool(const Snapshot&)> write);
  void open(const std::string& token,uint64_t now);
  void close();
  bool active(uint64_t now);
  bool training() const { return training_; }
  bool trainingButton(size_t row,bool longPress);
  std::function<ApiReply(const std::string&,const Form&,uint64_t)> networkApi;
  ApiReply handle(const std::string& method,const std::string& path,
                  const std::string& body,const std::string& token,uint64_t now);
 private:
  Session& session_;
  std::function<bool(const Snapshot&)> write_;
  bool open_=false,training_=false,trainingDone_=false;
  uint64_t touched_=0;
  std::string token_,lastId_,lastBody_,lastReply_;
  std::string stateJson(const Snapshot& state,const CivilTime& time) const;
  ApiReply configure(const Form& form,const std::string& body,uint64_t now,bool save);
};
} // namespace flipdo
