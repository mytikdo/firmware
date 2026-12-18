#include <FlipDoSetup.hpp>
#include "DemoNetwork.hpp"
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <sstream>

int main(int argc,char** argv) {
  if(argc!=3)return 2;
  setenv("TZ",flipdo::BerlinTZ,1);tzset();
  const std::string path=argv[1],token=argv[2];flipdo::Session session;
  if(std::filesystem::exists(path)) {
    std::ifstream f(path,std::ios::binary);const std::vector<uint8_t> data{std::istreambuf_iterator<char>(f),{}};
    if(!f||!flipdo::decode(data,session.engine.state)){std::cerr<<"Ungueltige Zustandsdatei; unveraendert belassen.\n";return 1;}
  }
  auto write=[&](const flipdo::Snapshot& s){
    const auto bytes=flipdo::encode(s);const auto tmp=path+".tmp";std::ofstream f(tmp,std::ios::binary|std::ios::trunc);
    f.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());f.flush();if(!f)return false;f.close();
    return bool(f)&&std::rename(tmp.c_str(),path.c_str())==0;
  };
  const auto start=std::chrono::steady_clock::now();
  auto uptime=[&](){return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count());};
  flipdo::SetupService setup(session,write);setup.open(token,uptime());
  DemoNetwork radio;flipdo::NetworkService network(session,radio);network.begin({},uptime());
  setup.networkApi=[&](const std::string& path,const flipdo::Form& form,uint64_t now){return network.handle(path,form,now);};
  std::cout<<std::unitbuf;std::string line;
  while(std::getline(std::cin,line)) {
    network.loop(uptime());
    if(session.tick(uptime())&&!write(session.engine.state)){std::cerr<<"Automatischer Stand nicht gespeichert.\n";}
    std::istringstream in(line);std::string method,pathName,requestToken,body;
    std::getline(in,method,'\t');std::getline(in,pathName,'\t');std::getline(in,requestToken,'\t');std::getline(in,body);
    flipdo::ApiReply result;
    if(pathName=="/api/sim-button"&&method=="POST") {
      result=setup.handle("POST","/api/touch","",requestToken,uptime());
      if(result.code==200) {
        flipdo::Form form;if(!flipdo::decodeForm(body,form)||(form["long"]!="0"&&form["long"]!="1"))result={400,"{\"ok\":false,\"error\":\"Ungültiger Tastentest\"}"};
        else if(!setup.training())result={409,"{\"ok\":false,\"error\":\"Bitte zuerst den Tastentest öffnen.\"}"};
        else setup.trainingButton(0,form["long"]=="1");
      }
    } else result=setup.handle(method,pathName,body,requestToken,uptime());
    std::cout<<"{\"code\":"<<result.code<<",\"data\":"<<result.body<<"}\n";
  }
}
