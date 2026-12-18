#include <FlipDoCore.hpp>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <iterator>

int main(int argc,char** argv) {
  if(argc!=2) {std::cerr<<"Usage: flipdo-sim STATE_FILE\n";return 2;}
  const std::string path=argv[1];
  setenv("TZ",flipdo::BerlinTZ,1); tzset();
  const auto start=std::chrono::steady_clock::now();
  auto uptime=[&](){return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now()-start).count());};
  flipdo::Session session;
  auto load=[&](){
    std::ifstream f(path,std::ios::binary);
    if(!f) return !std::filesystem::exists(path);
    const std::vector<uint8_t> data{std::istreambuf_iterator<char>(f),{}};
    return flipdo::decode(data,session.engine.state);
  };
  if(!load()) {std::cerr<<"Ungueltige Zustandsdatei. Unveraendert belassen: "<<path<<"\n";return 1;}
  auto save=[&](){
    const auto bytes=flipdo::encode(session.engine.state);
    const std::string tmp=path+".tmp";
    std::ofstream f(tmp,std::ios::binary|std::ios::trunc);
    f.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());f.flush();
    if(!f) return false;
    f.close();
    if(!f) return false;
    return std::rename(tmp.c_str(),path.c_str())==0;
  };
  std::cout<<std::unitbuf<<"TikDo Rechner-Konsole. help zeigt Befehle; quit beendet.\n"<<session.render(uptime());
  std::string line;bool dirty=false;
  while(std::getline(std::cin,line)) {
    if(line=="quit") break;
    if(line.size()>160) {std::cout<<"Befehl zu lang.\n";continue;}
    auto r=session.command(line,uptime()); dirty=dirty||r.changed;
    if(dirty) {
      if(save()) {dirty=false;std::cout<<"Gespeichert.\n";}
      else std::cerr<<"NICHT GESPEICHERT: Datei konnte nicht ersetzt werden.\n";
    }
    std::cout<<r.text;
    if(r.restart) {
      if(dirty) {std::cerr<<"Neustart abgebrochen.\n";continue;}
      session=flipdo::Session{};
      if(!load()) return 1;
      std::cout<<session.render(uptime());
    }
  }
  if(dirty && !save()) return 1;
  return 0;
}
