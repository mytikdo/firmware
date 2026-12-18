#include "HomeNetwork.hpp"
#include <WiFi.h>
#include <esp_sntp.h>
#include <esp_wifi.h>
#include <atomic>
#include <algorithm>

// Callback runs on the TCP/IP task. Only publish a scalar; main loop owns tasks,
// clock, storage and all JSON. This avoids races with button and setup actions.
static std::atomic<int32_t> synchronizedEpoch{0};
static void timeReceived(struct timeval* tv){
  if(tv&&tv->tv_sec>=946684800LL&&tv->tv_sec<=2145916799LL)synchronizedEpoch.store(static_cast<int32_t>(tv->tv_sec));
}
bool HomeNetwork::load(flipdo::NetworkCredentials& c){
  WiFi.persistent(false);WiFi.setAutoReconnect(false);WiFi.mode(WIFI_OFF);
  ready_=prefs_.begin("flipdo-net",false);if(!ready_)return false;
  if(!prefs_.isKey("home")){c={};return true;}
  const size_t size=prefs_.getBytesLength("home");if(size<4||size>100)return false;
  std::vector<uint8_t> bytes(size);
  return prefs_.getBytes("home",bytes.data(),size)==size&&flipdo::decodeNetwork(bytes,c);
}
bool HomeNetwork::radioIdle() const {
  return !portal_ && !wanted_ && !scanning_ && !ntp_ && WiFi.getMode()==WIFI_OFF;
}
void HomeNetwork::mode(){WiFi.mode(portal_?(wanted_||scanning_?WIFI_AP_STA:WIFI_AP):(wanted_||scanning_?WIFI_STA:WIFI_OFF));}
void HomeNetwork::setPortal(bool active){portal_=active;mode();}
bool HomeNetwork::store(const flipdo::NetworkCredentials& c){
  if(!ready_)return false;
  const auto bytes=flipdo::encodeNetwork(c);if(bytes.empty())return false;
  return prefs_.putBytes("home",bytes.data(),bytes.size())==bytes.size();
}
bool HomeNetwork::connect(const flipdo::NetworkCredentials& c){
  wanted_=true;expectedSsid_=c.ssid;mode();WiFi.setAutoReconnect(false);
  WiFi.setMinSecurity(c.password.empty()?WIFI_AUTH_OPEN:WIFI_AUTH_WPA2_PSK);
  const auto result=WiFi.begin(c.ssid.c_str(),c.password.empty()?nullptr:c.password.c_str());
  Serial.println("Heim-WLAN: Verbindungsversuch gestartet.");
  return result!=WL_CONNECT_FAILED;
}
void HomeNetwork::disconnect(){
  if(ntp_){esp_sntp_stop();ntp_=false;}
  synchronizedEpoch.store(0);
  if(wanted_)WiFi.disconnect(false,false);
  wanted_=false;expectedSsid_.clear();mode();
}
bool HomeNetwork::connected() const{
  if(!wanted_||WiFi.status()!=WL_CONNECTED||WiFi.localIP()==IPAddress(0,0,0,0))return false;
  wifi_ap_record_t accessPoint{};
  return esp_wifi_sta_get_ap_info(&accessPoint)==ESP_OK&&
    std::string(reinterpret_cast<const char*>(accessPoint.ssid),strnlen(reinterpret_cast<const char*>(accessPoint.ssid),32))==expectedSsid_;
}
bool HomeNetwork::startScan(){
  scanning_=true;mode();WiFi.scanDelete();
  const auto result=WiFi.scanNetworks(true,false,false,120);
  if(result==WIFI_SCAN_FAILED){scanning_=false;mode();return false;}
  return true;
}
int HomeNetwork::pollScan(std::vector<flipdo::NetworkInfo>& out){
  const auto count=WiFi.scanComplete();if(count==WIFI_SCAN_RUNNING)return -1;if(count<0)return -2;
  for(int i=0;i<count;++i){
    const std::string ssid=WiFi.SSID(i).c_str();if(ssid.empty()||ssid.size()>32||!flipdo::validTaskName(ssid))continue;
    const auto auth=WiFi.encryptionType(i);
    const bool supported=auth==WIFI_AUTH_OPEN||auth==WIFI_AUTH_WPA2_PSK||auth==WIFI_AUTH_WPA_WPA2_PSK||auth==WIFI_AUTH_WPA3_PSK||auth==WIFI_AUTH_WPA2_WPA3_PSK;
    flipdo::NetworkInfo n{ssid,int(WiFi.RSSI(i)),auth==WIFI_AUTH_OPEN,supported};
    auto existing=std::find_if(out.begin(),out.end(),[&](const flipdo::NetworkInfo& v){return v.ssid==ssid;});
    if(existing!=out.end()){if(n.rssi>existing->rssi)*existing=n;}
    else if(out.size()<30)out.push_back(n);
  }
  std::sort(out.begin(),out.end(),[](const flipdo::NetworkInfo& a,const flipdo::NetworkInfo& b){return a.rssi>b.rssi;});
  return int(out.size());
}
void HomeNetwork::stopScan(){if(scanning_){esp_wifi_scan_stop();WiFi.scanDelete();scanning_=false;mode();}}
int64_t HomeNetwork::takeTime(){
  if(connected()&&!ntp_){
    synchronizedEpoch.store(0);sntp_set_time_sync_notification_cb(timeReceived);
    sntp_set_sync_interval(3600000);
    configTzTime(flipdo::BerlinTZ,"pool.ntp.org","time.cloudflare.com","time.google.com");ntp_=true;
  }
  return synchronizedEpoch.exchange(0);
}
