#include "SetupPortal.hpp"
#include "web_assets.generated.h"
#include <WiFi.h>
#include <esp_system.h>
#include <esp_timer.h>

static uint64_t currentMs(){return static_cast<uint64_t>(esp_timer_get_time()/1000);}
static String randomKey(size_t count) {
  const char alphabet[]="ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
  String key;key.reserve(count);for(size_t i=0;i<count;++i)key+=alphabet[esp_random()%(sizeof(alphabet)-1)];return key;
}
bool SetupPortal::start(uint64_t now) {
  if(running_) {Serial.println("Einrichtung ist bereits aktiv. In der Seite bei Bedarf die Sitzung verlaengern.");return true;}
  char suffix[7];std::snprintf(suffix,sizeof(suffix),"%06X",static_cast<unsigned>((ESP.getEfuseMac()>>24)&0xffffff));
  const String ssid=String("TikDo-")+suffix;
  radio_.setPortal(true);
  // The radio supplies entropy. No HTTP service until WPA2 is configured.
  if(!(WiFi.getMode() & WIFI_AP)) {radio_.setPortal(false); return false;}
  key_ = tikdo::makeSetupKey([] { return esp_random(); });
  if(!WiFi.softAP(ssid.c_str(),key_.data(),1,0,2,false,WIFI_AUTH_WPA2_PSK,WIFI_CIPHER_TYPE_CCMP) ||
     !WiFi.softAPConfig(IPAddress(192,168,4,1),IPAddress(192,168,4,1),IPAddress(255,255,255,0))) {
    key_.fill(0);
    WiFi.softAPdisconnect(true);
    radio_.setPortal(false);Serial.println("Einrichtung: Geraete-WLAN konnte nicht gestartet werden.");return false;
  }
  service_.open(randomKey(32).c_str(),now);closingAt_=0;
  if(!handlers_) {
    const char* names[]={"Host","Origin","X-FlipDo-Token","Content-Type"};server_.collectHeaders(names,4);
    server_.onNotFound([this](){request();});handlers_=true;
  }
  dns_.start(53,"*",WiFi.softAPIP());server_.begin();running_=true;
  Serial.println("\nTikDo Einrichtung geoeffnet (10 Minuten ohne Bedienung).");
  Serial.printf("WLAN: %s\nWPA2: Sitzungsschluessel auf dem Display ablesen.\nAdresse: http://192.168.4.1\n",ssid.c_str());
  Serial.println("Mit dem Handy verbinden; 'Ohne Internet verwenden' waehlen. Beenden: Webseite oder setup off.");
  return true;
}
void SetupPortal::stop(){key_.fill(0);service_.close();if(!running_)return;network_.endSetup(currentMs());dns_.stop();server_.stop();WiFi.softAPdisconnect(true);radio_.setPortal(false);running_=false;closingAt_=0;Serial.println("Einrichtung beendet. Geraete-WLAN ausgeschaltet; Heim-WLAN wird nach Bedarf synchronisiert.");}
void SetupPortal::headers(){
  server_.sendHeader("Cache-Control","no-store");server_.sendHeader("X-Content-Type-Options","nosniff");
  server_.sendHeader("X-Frame-Options","DENY");server_.sendHeader("Referrer-Policy","no-referrer");
  server_.sendHeader("Content-Security-Policy","default-src 'self'; script-src 'self'; style-src 'self'; img-src 'self' data:; connect-src 'self'; base-uri 'none'; frame-ancestors 'none'; form-action 'self'");
}
void SetupPortal::json(int code,const std::string& body){headers();server_.send(code,"application/json; charset=utf-8",body.c_str());}
void SetupPortal::request(){
  // The setup server must never become a management endpoint on the home LAN.
  if(server_.client().localIP()!=WiFi.softAPIP()||(WiFi.status()==WL_CONNECTED&&server_.client().localIP()==WiFi.localIP())){json(403,"{\"ok\":false,\"error\":\"Bitte mit dem TikDo-Einrichtungs-WLAN verbinden.\"}");return;}
  const String path=server_.uri(),host=server_.header("Host"),origin=server_.header("Origin");
  const bool knownHost=host=="192.168.4.1"||host=="192.168.4.1:80";
  if(!knownHost) {
    if(server_.method()==HTTP_GET&&!path.startsWith("/api/")){headers();server_.sendHeader("Location","http://192.168.4.1/");server_.send(302,"text/plain","");}
    else json(403,"{\"ok\":false,\"error\":\"Bitte die Einrichtung direkt unter http://192.168.4.1 öffnen.\"}");
    return;
  }
  if(!origin.isEmpty()&&origin!="http://192.168.4.1"&&origin!="http://192.168.4.1:80") {json(403,"{\"ok\":false,\"error\":\"Diese Verbindung ist nicht erlaubt.\"}");return;}
  if(path.startsWith("/api/")) {
    if(server_.method()==HTTP_POST&&!server_.header("Content-Type").startsWith("application/x-www-form-urlencoded")){json(415,"{\"ok\":false,\"error\":\"Ungültiges Eingabeformat.\"}");return;}
    // WebServer parses URL-encoded forms. Re-encode once, preserving duplicate
    // names so the common parser rejects them instead of silently choosing one.
    std::string body;
    auto encode=[](const String& s){std::string out;const char* h="0123456789ABCDEF";for(size_t i=0;i<s.length();++i){const auto c=static_cast<unsigned char>(s[i]);out+='%';out+=h[c>>4];out+=h[c&15];}return out;};
    for(int i=0;i<server_.args();++i){if(i)body+='&';body+=encode(server_.argName(i))+'='+encode(server_.arg(i));}
    const auto result=service_.handle(server_.method()==HTTP_GET?"GET":server_.method()==HTTP_POST?"POST":"OTHER",path.c_str(),body,server_.header("X-FlipDo-Token").c_str(),currentMs());
    json(result.code,result.body);if(path=="/api/finish"&&result.code==200)closingAt_=currentMs()+500;return;
  }
  if(server_.method()!=HTTP_GET){server_.send(405,"text/plain","GET required");return;}
  if(path=="/"||path=="/index.html"){headers();server_.sendHeader("Content-Encoding","gzip");server_.send_P(200,"text/html; charset=utf-8",reinterpret_cast<const char*>(kWebIndex),sizeof(kWebIndex));}
  else if(path=="/app.js"){headers();server_.sendHeader("Content-Encoding","gzip");server_.send_P(200,"application/javascript; charset=utf-8",reinterpret_cast<const char*>(kWebApp),sizeof(kWebApp));}
  else if(path=="/style.css"){headers();server_.sendHeader("Content-Encoding","gzip");server_.send_P(200,"text/css; charset=utf-8",reinterpret_cast<const char*>(kWebStyle),sizeof(kWebStyle));}
  else {headers();server_.sendHeader("Location","http://192.168.4.1/");server_.send(302,"text/plain","");}
}
void SetupPortal::loop(uint64_t now){
  if(!running_)return;
  if(closingAt_){if(now>=closingAt_)stop();return;}
  if(!service_.active(now)){stop();return;}
  dns_.processNextRequest();server_.handleClient();
}
