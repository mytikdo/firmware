#include <TikDoVersion.hpp>
#include <Arduino.h>
#include <Preferences.h>
#include <esp_timer.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <driver/gpio.h>
#include <driver/rtc_io.h>
#include <esp_attr.h>
#include "TikDoDeepProbe.hpp"
#include "TikDoProductSleep.hpp"
#include <sys/time.h>
#include "TikDoSleepPolicy.hpp"
#include "TikDoSleepTrace.hpp"
#include <esp32-hal-cpu.h>
#include <FlipDoCore.hpp>
#include "board_config.h"
#include "TikDoButtonPolicy.hpp"
#include "TikDoWakeStub.hpp"
static_assert(A0==18 && A1==17 && A2==16 && A3==15 && A4==14 && A5==8, "Unexpected Feather Arduino pin map");
constexpr bool deepPinsMatch() {
  for(size_t i=0;i<kButtonPins.size();++i)
    if(kButtonPins[i]!=tikdo::deepProbePins[i]) return false;
  return kSetupPin==tikdo::deepProbePins[6];
}
static_assert(deepPinsMatch(), "Deep wake mask differs from board pins");
#include "SetupPortal.hpp"
#include "TikDoEpaper.hpp"
#include "TikDoBattery.hpp"
#include <cstdlib>
#include <ctime>

flipdo::Session session;
Preferences storage;
std::array<flipdo::Button,6> buttons;
bool storageReady=false, dirty=false;
std::string line;
bool overflow=false;
bool writeSnapshot(const flipdo::Snapshot& snapshot);
flipdo::SetupService setupService(session,writeSnapshot);
HomeNetwork homeRadio;
flipdo::NetworkService homeNetwork(session,homeRadio,true);
SetupPortal portal(setupService,homeRadio,homeNetwork);
flipdo::Button setupButton;
// Product sleep is armed after GPIO initialization, unless service is active.
bool sleepEnabled=false;
uint32_t lastActivity=0, sleepCount=0, gpioWakes=0, timerWakes=0;
uint64_t sleptUs=0;
const char* sleepBlock="disabled";
// RTC marker is valid only on a hardware deep-sleep wake, never on a cold/reset boot.
RTC_DATA_ATTR uint32_t deepProbeCookie=0;
RTC_DATA_ATTR tikdo::ProductRecord productRecord{};
RTC_DATA_ATTR uint32_t productCycles=0;
RTC_DATA_ATTR tikdo::SleepTrace sleepTrace{};
uint8_t lightWakePending=0;
constexpr uint32_t reserveCookie=0x544B4241u;
bool reserveMode=false,reserveScreenPending=false;
bool timerBatteryOpportunity=false;
uint32_t reserveRecoverySince=0,reserveRecoverySequence=0;
bool reserveRecoveryPending=false;
bool firstProductPoll=false, resumeMaintenance=false, productDeepEnabled=true;
tikdo::WakeInputCapture wakeInputs;
RTC_DATA_ATTR uint32_t lastTaskWakeDuration=0;
RTC_DATA_ATTR uint32_t lastTaskWakeGap=0;
RTC_DATA_ATTR uint8_t lastTaskWakeKey=0,lastTaskWakeEvent=0;
RTC_DATA_ATTR uint64_t lastTaskWakeMask=0;
RTC_DATA_ATTR uint32_t lastTaskWakeCycle=0,lastTaskWakeSeedMs=0,lastTaskWakePollMs=0;
RTC_DATA_ATTR uint8_t lastTaskWakeSeedDown=0;
RTC_DATA_ATTR tikdo::EarlyWake lastEarlyWake{};
RTC_DATA_ATTR uint64_t lastSdkWakeMask=0;
// R4.6.6: keep the complete first two seconds of application polling visible,
// not only the first latched wake gesture. No serial output in the hot path.
RTC_DATA_ATTR uint32_t followupCycle=0,followupFirstPoll=0,followupMaxGap=0;
RTC_DATA_ATTR uint32_t followupMaxCommand=0,followupMaxPublish=0,followupEvents=0;
RTC_DATA_ATTR uint8_t followupKeys=0;
bool trackFollowup=false;
uint32_t followupPreviousPoll=0;
void recordFollowupPoll(uint32_t now) {
  if(!trackFollowup)return;
  if(followupFirstPoll==0)followupFirstPoll=now;
  else followupMaxGap=std::max(followupMaxGap,uint32_t(now-followupPreviousPoll));
  followupPreviousPoll=now;
  // Include a gap crossing the end of the observation window.
  if(uint32_t(now-followupFirstPoll)>=2000u)trackFollowup=false;
}
// Last non-retained boot persists through subsequent normal deep sleeps,
// including the Setup wake used to retrieve the diagnostic. Not NVS data.
RTC_DATA_ATTR uint32_t lastRecoveryReset=0,lastRecoveryWake=0,lastRecoveryFlags=0;
uint32_t currentReset=0,currentWake=0;

int64_t wallMillis() {
  timeval tv{};if(gettimeofday(&tv,nullptr)!=0)return -1;
  return int64_t(tv.tv_sec)*1000+tv.tv_usec/1000;
}
bool serviceMode=false;
uint32_t lastUsbSeen=0;
bool rawButtonsReleased();
bool buttonsIdle();
void printPower();
bool usbGuard() {
  const auto now=millis();
  const bool connected=bool(Serial) || Serial.available()>0;
  if(connected)lastUsbSeen=now;
  return tikdo::usbSleepGuard(serviceMode,connected,now,lastUsbSeen);
}
void enterService() {
  serviceMode=true;
  sleepEnabled=false;
  sleepBlock="service";
  Serial.println("[PWR] SERVICE latched; USB monitor/upload allowed; sleep on to resume");
}
bool batteryOpportunity=false,networkOpportunity=false;
bool transitionGuard=false,setupAfterGuard=false;
std::vector<std::string> deferredGestures;
unsigned deepWakeCode=0;
uint64_t deepWakeMask=0;
void restoreDeepInputs() {
  for(int pin:tikdo::deepProbePins) {
    const auto gpio=static_cast<gpio_num_t>(pin);
    rtc_gpio_hold_dis(gpio);
    rtc_gpio_deinit(gpio);
    pinMode(pin,INPUT_PULLUP);
  }
}
// Product deep sleep: application snapshot is already persisted and validated.
// Hardware wake is level-sensitive. The latched EXT1 mask survives a released key.
bool armProductDeepSleep(bool* panelLost) {
  if(panelLost)*panelLost=false;
  bool ok=true;
  for(int pin:tikdo::deepProbePins) {
    const auto gpio=static_cast<gpio_num_t>(pin);
    if(rtc_gpio_init(gpio)!=ESP_OK || rtc_gpio_set_direction(gpio,RTC_GPIO_MODE_INPUT_ONLY)!=ESP_OK ||
       rtc_gpio_pullup_en(gpio)!=ESP_OK || rtc_gpio_pulldown_dis(gpio)!=ESP_OK) {ok=false;break;}
  }
  if(ok) ok=esp_sleep_enable_ext1_wakeup(tikdo::deepProbeMask(),ESP_EXT1_WAKEUP_ANY_LOW)==ESP_OK;
  if(ok) for(int pin:tikdo::deepProbePins)
    if(rtc_gpio_get_level(static_cast<gpio_num_t>(pin))==0) {ok=false;break;}
  if(!ok || usbGuard()) {
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT1);
    restoreDeepInputs();return false;
  }
  if(!tikdo::epaperFastHold()) {
    if(panelLost)*panelLost=true;
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT1);
    restoreDeepInputs();return false;
  }
  bool stillReleased=true;
  for(int pin:tikdo::deepProbePins) if(rtc_gpio_get_level(static_cast<gpio_num_t>(pin))==0) stillReleased=false;
  if(!stillReleased || usbGuard()) {
    tikdo::epaperFastResumeAfterHold();
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT1);
    restoreDeepInputs();return false;
  }
  deepProbeCookie=tikdo::productCookie;
  gpio_deep_sleep_hold_en();
  tikdo::armProductWakeStub(true);
  esp_deep_sleep_start();
  // Defensive fallback in case the sleep call unexpectedly returns.
  tikdo::armProductWakeStub(false);
  deepProbeCookie=0;
  tikdo::epaperFastRelease(false);
  if(panelLost)*panelLost=true;
  gpio_deep_sleep_hold_dis();
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT1);
  restoreDeepInputs();return false;
}
bool configureSleepWake() {
  for(int pin:kButtonPins) {
    if(gpio_wakeup_enable(static_cast<gpio_num_t>(pin),GPIO_INTR_LOW_LEVEL)!=ESP_OK) return false;
  }
  return gpio_wakeup_enable(static_cast<gpio_num_t>(kSetupPin),GPIO_INTR_LOW_LEVEL)==ESP_OK &&
         esp_sleep_enable_gpio_wakeup()==ESP_OK;
}
bool rawButtonsReleased() {
  if(digitalRead(kSetupPin)==LOW) return false;
  for(int pin:kButtonPins) if(digitalRead(pin)==LOW) return false;
  return true;
}
bool buttonsIdle() {
  if(!setupButton.idle() || !rawButtonsReleased()) return false;
  for(const auto& b:buttons) if(!b.idle()) return false;
  return true;
}
void armSleep() {
  sleepEnabled=configureSleepWake();
  lastActivity=millis();
  sleepBlock=sleepEnabled?"armed":"GPIO config failed";
}
void printPower() {
  Serial.printf("[PWR] R4.7 M09.5 retained + I2C gated | CPU %u MHz | sleep %s | last gate %s | cycles %lu | GPIO %lu | timer %lu | sleep calls ms %llu\n",
    unsigned(getCpuFrequencyMhz()),serviceMode?"service":sleepEnabled?"armed":"off",sleepBlock,
    static_cast<unsigned long>(sleepCount),static_cast<unsigned long>(gpioWakes),
    static_cast<unsigned long>(timerWakes),static_cast<unsigned long long>(sleptUs/1000));
  if(reserveMode)Serial.println("[BAT] reserve active; tasks locked, timer 120 s; recharge to resume");
  Serial.printf("[PWR] product deep cycles %lu | clock %s | RTC wake %u | retained maintenance %s | deep %s\n",
    static_cast<unsigned long>(productCycles),session.clock.valid()?"valid":"invalid",deepWakeCode,resumeMaintenance?"deferred":"ready",productDeepEnabled?"enabled":"disabled");
  Serial.printf("[PWR] ESP-IDF %s\n",esp_get_idf_version());
  Serial.printf("[PWR] retained sleep deep=%lu (task=%lu setup=%lu timer=%lu ambiguous=%lu) light=%lu (GPIO=%lu timer=%lu other=%lu) armReject=%lu lightReject=%lu\n",
    (unsigned long)sleepTrace.deepWakes,(unsigned long)sleepTrace.deepTask,(unsigned long)sleepTrace.deepSetup,
    (unsigned long)sleepTrace.deepTimer,(unsigned long)sleepTrace.deepAmbiguous,(unsigned long)sleepTrace.lightWakes,
    (unsigned long)sleepTrace.lightGpio,(unsigned long)sleepTrace.lightTimer,(unsigned long)sleepTrace.lightOther,
    (unsigned long)sleepTrace.deepArmReject,(unsigned long)sleepTrace.lightReject);
  Serial.printf("[PWR] retained sleep last=%s elapsed=%lu ms wakeCode=%lu epochUTC=%llu lastDeepBlock=%s lastLightFallback=%s\n",
    tikdo::sleepModeName(sleepTrace.lastMode),(unsigned long)sleepTrace.lastElapsedMs,
    (unsigned long)sleepTrace.lastWakeCode,(unsigned long long)sleepTrace.lastWakeEpoch,
    tikdo::deepBlockName(sleepTrace.lastDeepBlock),tikdo::deepBlockName(sleepTrace.lastLightFallback));
  Serial.printf("[PWR] retained task key=%u event=%s source=%s duration=%lu ms deepCycle=%lu lightCount=%lu epochUTC=%llu events=%lu bootMs=%lu priorSleep=%s priorWakeCode=%lu deepBlockAtEvent=%s\n",
    unsigned(sleepTrace.lastTaskKey),sleepTrace.lastTaskEvent==2?"LANG":sleepTrace.lastTaskEvent==1?"KURZ":"none",
    tikdo::gestureOriginName(sleepTrace.lastTaskOrigin),(unsigned long)sleepTrace.lastTaskDurationMs,
    (unsigned long)sleepTrace.lastTaskDeepCycle,(unsigned long)sleepTrace.lastTaskLightCount,
    (unsigned long long)sleepTrace.lastTaskEpoch,(unsigned long)sleepTrace.taskEvents,
    (unsigned long)sleepTrace.lastTaskBootMs,tikdo::sleepModeName(sleepTrace.lastTaskPreviousMode),
    (unsigned long)sleepTrace.lastTaskPreviousWakeCode,tikdo::deepBlockName(sleepTrace.lastTaskDeepBlock));
  Serial.printf("[PWR] last task wake key=%u event=%s duration=%lu ms maxPollGap=%lu ms\n",
    unsigned(lastTaskWakeKey),lastTaskWakeEvent==2?"LANG":lastTaskWakeEvent==1?"KURZ":"none",
    static_cast<unsigned long>(lastTaskWakeDuration),static_cast<unsigned long>(lastTaskWakeGap));
  Serial.printf("[PWR] task wake cycle=%lu mask=0x%llx seedDown=0x%02x seed=%lu ms firstPoll=%lu ms\n",
    static_cast<unsigned long>(lastTaskWakeCycle),static_cast<unsigned long long>(lastTaskWakeMask),
    unsigned(lastTaskWakeSeedDown),static_cast<unsigned long>(lastTaskWakeSeedMs),static_cast<unsigned long>(lastTaskWakePollMs));
  Serial.printf("[PWR] followup cycle=%lu firstPoll=%lu maxGap=%lu commandMax=%lu publishMax=%lu events=%lu keys=0x%02x (ms)\n",
    (unsigned long)followupCycle,(unsigned long)followupFirstPoll,(unsigned long)followupMaxGap,
    (unsigned long)followupMaxCommand,(unsigned long)followupMaxPublish,(unsigned long)followupEvents,unsigned(followupKeys));
  Serial.printf("[PWR] wake stub ran=%lu cause=0x%lx raw=0x%lx live=0x%lx sdk=0x%llx key=0x%lx result=%lu hold=%lu ms cpu=%lu MHz feeds=%lu\n",
    (unsigned long)lastEarlyWake.ran,(unsigned long)lastEarlyWake.cause,(unsigned long)lastEarlyWake.raw,
    (unsigned long)lastEarlyWake.live,(unsigned long long)lastSdkWakeMask,(unsigned long)lastEarlyWake.key,
    (unsigned long)lastEarlyWake.result,(unsigned long)lastEarlyWake.duration,(unsigned long)lastEarlyWake.cpuMHz,(unsigned long)lastEarlyWake.feedRounds);
  Serial.printf("[PWR] boot reset=%lu wake=%lu | last non-retained reset=%lu wake=%lu flags=0x%lx\n",
    (unsigned long)currentReset,(unsigned long)currentWake,(unsigned long)lastRecoveryReset,
    (unsigned long)lastRecoveryWake,(unsigned long)lastRecoveryFlags);
}

uint64_t uptime() { return static_cast<uint64_t>(esp_timer_get_time()/1000); }
bool writeSnapshot(const flipdo::Snapshot& snapshot) {
  if(!storageReady)return false;
  const auto bytes=flipdo::encode(snapshot);
  if(storage.putBytes("state",bytes.data(),bytes.size())!=bytes.size())return false;
  dirty=false;return true;
}
bool persist() {
  if(!dirty) return true;
  if(!storageReady) { Serial.println("NICHT GESPEICHERT: Speicher nicht verfuegbar; vorhandene Daten bleiben unangetastet."); return false; }
  if(!writeSnapshot(session.engine.state)) {
    Serial.println("NICHT GESPEICHERT: Schreiben fehlgeschlagen. Vor Neustart erneut versuchen."); return false;
  }
  dirty=false; if(Serial)Serial.println("Auf Geraet gespeichert."); return true;
}
// Low-battery standby is independent of valid time and task scheduling.
// A cold boot samples before starting the radio or publishing a task image.
bool initialBatterySample() {
  const auto before=tikdo::batterySampleSequence(),start=millis();
  while(tikdo::batterySampleSequence()==before && uint32_t(millis()-start)<500u) {
    tikdo::batteryLoop();delay(2);
  }
  return tikdo::batterySampleSequence()!=before;
}
void enterReserve(bool displayNeeded) {
  reserveMode=true;reserveScreenPending=displayNeeded;
  digitalWrite(LED_BUILTIN,LOW);
  if(displayNeeded)tikdo::batteryReserveMode();
  if(displayNeeded) {
    const bool saved=persist() && storageReady;
    if(portal.running())portal.stop();
    homeRadio.stopScan();homeRadio.disconnect();
    deferredGestures.clear();
    tikdo::epaperUpdate(tikdo::makeChargeView(saved,tikdo::batteryHealthState().mv<tikdo::batteryLastRefreshMinMv),true);
  }
  reserveRecoveryPending=false;
  sleepEnabled=false;serviceMode=false;sleepBlock="battery reserve";
  Serial.println("[BAT] RESERVE: tasks locked, radio off, wait for charging");
}
void reserveLoop() {
  if(reserveScreenPending) {
    bool ok=false;
    if(!tikdo::epaperChargeFinished(ok)){delay(5);return;}
    reserveScreenPending=false;
    Serial.println(ok?"[BAT] charge screen refresh complete; panel off":"[BAT] charge screen refresh failed; panel off or unavailable");
  }
  const bool host=bool(Serial) || Serial.available()>0;
  tikdo::batteryHostPresent(host);
  tikdo::batteryLoop();
  // Read-only diagnostics; never dispatch task, setup or NVS commands here.
  while(Serial.available()) {
    const char c=static_cast<char>(Serial.read());
    if(c=='\r')continue;
    if(c=='\n') {
      if(!overflow && line=="power")printPower();
      else if(!overflow && line=="battery")tikdo::batteryRequest();
      else if(!overflow && line=="service")Serial.println("[BAT] reserve service: power / battery; charge to resume");
      else Serial.println("[BAT] reserve: only power / battery / service");
      line.clear();overflow=false;
    } else if(!overflow) {if(line.size()<160)line.push_back(c);else {line.clear();overflow=true;}}
  }
  const auto health=tikdo::batteryHealthState();
  if(health.recovered()) {
    if(!reserveRecoveryPending) {
      reserveRecoveryPending=true;reserveRecoverySince=millis();reserveRecoverySequence=tikdo::batterySampleSequence();
    }
    if(uint32_t(millis()-reserveRecoverySince)>=2000u) {
      if(tikdo::batterySampleSequence()!=reserveRecoverySequence && tikdo::batteryIdle()) {
        Serial.println("[BAT] recovery confirmed; restarting with saved tasks");
        Serial.flush();delay(20);ESP.restart();
      }
      if(tikdo::batterySampleSequence()==reserveRecoverySequence && tikdo::batteryIdle())tikdo::batteryRequest();
    }
    delay(5);return;
  }
  reserveRecoveryPending=false;
  // USB host gets diagnostics. A wall charger need not enumerate: timer checks
  // the actual gauge every two minutes. Setup can request an earlier check.
  if(usbGuard() || !tikdo::batteryIdle()){delay(5);return;}
  if(!tikdo::batteryDeepReady())Serial.println("[BAT] reserve: I2C release failed; sleeping with bus powered");
  esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);
  const auto pin=static_cast<gpio_num_t>(kSetupPin);
  if(rtc_gpio_init(pin)==ESP_OK && rtc_gpio_set_direction(pin,RTC_GPIO_MODE_INPUT_ONLY)==ESP_OK &&
     rtc_gpio_pullup_en(pin)==ESP_OK && rtc_gpio_pulldown_dis(pin)==ESP_OK && rtc_gpio_get_level(pin)!=0) {
    if(esp_sleep_enable_ext1_wakeup(uint64_t(1)<<kSetupPin,ESP_EXT1_WAKEUP_ANY_LOW)!=ESP_OK)
      Serial.println("[BAT] reserve Setup wake unavailable; timer fallback");
  }
  // Held Setup must not cause an immediate reset loop; timer remains available.
  if(esp_sleep_enable_timer_wakeup(uint64_t(tikdo::reservePollMs)*1000ULL)!=ESP_OK) {
    rtc_gpio_deinit(pin);pinMode(kSetupPin,INPUT_PULLUP);delay(100);return;
  }
  if(usbGuard()){esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_ALL);rtc_gpio_deinit(pin);pinMode(kSetupPin,INPUT_PULLUP);return;}
  deepProbeCookie=reserveCookie;
  gpio_deep_sleep_hold_en();esp_deep_sleep_start();
  deepProbeCookie=0;gpio_deep_sleep_hold_dis();rtc_gpio_deinit(pin);pinMode(kSetupPin,INPUT_PULLUP);
}
void process(const std::string& command) {
  if(command=="power"){printPower();return;}
  if(command=="service") {enterService();return;}
  if(command=="sleep on") {
    serviceMode=false;productDeepEnabled=true;armSleep();
    Serial.println(sleepEnabled?"[PWR] Sleep armed (product Deep Sleep with valid clock); USB gate remains active.":"[PWR] GPIO wake configuration failed; sleep disabled.");return;
  }
  if(command=="sleep light") {
    serviceMode=false;productDeepEnabled=false;armSleep();
    Serial.println("[PWR] Light Sleep only until sleep on or reboot");return;
  }
  if(command=="sleep off") {sleepEnabled=false;sleepBlock="disabled";Serial.println("[PWR] Sleep disabled");return;}
  if(command=="ntp now") {
    const bool requested=homeNetwork.requestOpportunity(uptime(),true);
    Serial.println(requested?"[NTP] manual attempt queued":"[NTP] no standby WLAN connection to request");return;
  }
  if(transitionGuard) {
    if(command=="status"){Serial.println("[NTP] schedule transition pending; state not advanced");Serial.print(session.render(uptime()).c_str());return;}
    if(command=="setup"){setupAfterGuard=true;return;}
    if(command.rfind("press ",0)==0 || command.rfind("hold ",0)==0){deferredGestures.push_back(command);return;}
    if(command!="battery" && command!="network"){Serial.println("[NTP] schedule transition pending; repeat command after time check");return;}
  }
  if(command=="battery"){tikdo::batteryRequest();return;}
  if(command=="display refresh"){tikdo::epaperForceRefresh();return;}
  if(command=="setup"){portal.start(uptime());return;}
  if(command=="setup off"){portal.stop();return;}
  if(command=="network"){Serial.println(homeNetwork.status(uptime()).c_str());return;}
  if(setupService.training()&&(command.rfind("press ",0)==0||command.rfind("hold ",0)==0)) {
    if(command.size()==7&&command[6]>='1'&&command[6]<='6')setupService.trainingButton(command[6]-'1',false);
    else if(command.size()==6&&command[5]>='1'&&command[5]<='6')setupService.trainingButton(command[5]-'1',true);
    Serial.println("Separate Testaufgabe aktiv. Echte Aufgaben unveraendert.");return;
  }
  const auto reply=session.command(command,uptime());
  dirty=dirty||reply.changed;
  const bool saved=persist();
  if(Serial)Serial.print(reply.text.c_str());
  if(reply.restart) {
    if(saved) { Serial.flush(); delay(100); ESP.restart(); }
    else Serial.println("Neustart abgebrochen: Aenderungen sind noch nicht gespeichert.");
  }
}
void setup() {
  const auto wakeCause=esp_sleep_get_wakeup_cause();
  currentReset=uint32_t(esp_reset_reason());currentWake=uint32_t(wakeCause);
  const auto earlyWake=tikdo::consumeProductWakeStub();
  const bool hardwareWake=wakeCause==ESP_SLEEP_WAKEUP_EXT1 || wakeCause==ESP_SLEEP_WAKEUP_TIMER;
  const bool releaseProduct=deepProbeCookie==tikdo::productCookie;
  const bool fromReserve=deepProbeCookie==reserveCookie && hardwareWake;
  uint32_t productElapsedMs=0;
  const int64_t wakeWall=wallMillis();
  const bool recordValid=releaseProduct && tikdo::validProduct(productRecord);
  const bool elapsedValid=recordValid && tikdo::productElapsed(productRecord,wakeWall,productElapsedMs);
  const bool fromProduct=releaseProduct && hardwareWake && recordValid && elapsedValid;
  if(!fromProduct && !fromReserve) {
    lastRecoveryReset=currentReset;lastRecoveryWake=currentWake;
    // 1=cookie, 2=hardware wake, 4=record checksum/fields, 8=elapsed valid, 16=stub ran
    lastRecoveryFlags=(releaseProduct?1u:0u)|(hardwareWake?2u:0u)|(recordValid?4u:0u)|
        (elapsedValid?8u:0u)|(earlyWake.ran?16u:0u);
  }
  if(!fromProduct && !fromReserve) {
    sleepTrace={};
    followupCycle=0;followupFirstPoll=0;followupMaxGap=0;
    followupMaxCommand=0;followupMaxPublish=0;followupEvents=0;followupKeys=0;
  }
  if(!fromProduct){productCycles=0;lastTaskWakeDuration=0;lastTaskWakeGap=0;lastTaskWakeKey=0;lastTaskWakeEvent=0;lastTaskWakeMask=0;lastTaskWakeCycle=0;lastTaskWakeSeedMs=0;lastTaskWakePollMs=0;lastTaskWakeSeedDown=0;lastEarlyWake={};lastSdkWakeMask=0;}
  if((fromProduct || fromReserve) && wakeCause==ESP_SLEEP_WAKEUP_EXT1) deepWakeMask=esp_sleep_get_ext1_wakeup_status();
  const uint64_t sdkWakeMask=deepWakeMask;
  if(fromProduct && wakeCause==ESP_SLEEP_WAKEUP_EXT1)
    deepWakeMask=tikdo::earlyWakeMask(earlyWake,sdkWakeMask);
  const bool measuredTask=fromProduct && wakeCause==ESP_SLEEP_WAKEUP_EXT1 && tikdo::measuredEarlyTask(earlyWake,sdkWakeMask);
  deepProbeCookie=0;
  // Release any stale individual holds even on a reset that lost the RTC
  // cookie. Cold boots are allowed to cut the panel supply.
  tikdo::epaperFastRelease(fromProduct);
  gpio_deep_sleep_hold_dis();
  if(releaseProduct || fromReserve)restoreDeepInputs();
  if(fromProduct) {
    sleepTrace.noteDeep(tikdo::deepProbeCode(deepWakeMask,wakeCause==ESP_SLEEP_WAKEUP_TIMER),
                        productElapsedMs,tikdo::epochSeconds(wakeWall));
    // Capture the physical wake keys as soon as the RTC GPIOs are restored,
    // before USB/radio/NVS/EPD initialization.
    const auto now=millis();
    // Preserve the last known task report across timer, Setup and
    // ambiguous EXT1 wakes. Ambiguous wakes have their own trace counter.
    const bool taskWakeReport=wakeCause==ESP_SLEEP_WAKEUP_EXT1 && (deepWakeMask&uint64_t(tikdo::taskWakePins));
    if(taskWakeReport) {
      lastTaskWakeKey=0;lastTaskWakeEvent=0;lastTaskWakeDuration=0;lastTaskWakeGap=0;
      lastTaskWakeMask=deepWakeMask;lastTaskWakeCycle=productCycles;
      lastTaskWakeSeedMs=now;lastTaskWakePollMs=0;lastTaskWakeSeedDown=0;
      lastEarlyWake=earlyWake;lastSdkWakeMask=sdkWakeMask;
    }
    for(size_t i=0;i<6;++i) {
      const bool down=digitalRead(kButtonPins[i])==LOW;
      if(taskWakeReport && down)lastTaskWakeSeedDown|=uint8_t(1u<<i);
      if(measuredTask && earlyWake.key==(uint32_t(1)<<kButtonPins[i]))
        wakeInputs.seedCaptured(buttons[i],unsigned(i),down,now,earlyWake.duration,earlyWake.result!=3);
      else wakeInputs.seed(buttons[i],unsigned(i),deepWakeMask & (uint64_t(1)<<kButtonPins[i]),down,now,
                           measuredTask && earlyWake.result==1);
    }
    wakeInputs.seed(setupButton,6,deepWakeMask & (uint64_t(1)<<kSetupPin),digitalRead(kSetupPin)==LOW,now);
    firstProductPoll=true;
    if(deepWakeMask & uint64_t(tikdo::taskWakePins)) {
      followupCycle=productCycles;followupFirstPoll=0;followupMaxGap=0;
      followupMaxCommand=0;followupMaxPublish=0;followupEvents=0;followupKeys=0;
      trackFollowup=true;
    }
  }
  // Feather 5477: unused LED outputs. Preserve I2C power and ePaper RAM.
  pinMode(LED_BUILTIN,OUTPUT);digitalWrite(LED_BUILTIN,LOW);
  pinMode(PIN_NEOPIXEL,OUTPUT);digitalWrite(PIN_NEOPIXEL,LOW); // NeoPixel data, no backfeed
  pinMode(NEOPIXEL_POWER,OUTPUT);digitalWrite(NEOPIXEL_POWER,LOW); // NeoPixel power enable
  const bool reducedClock=setCpuFrequencyMhz(80);
  Serial.begin(115200);
  // Cold boot: give host enumeration time. A fast wake must not pay
  // a fixed 15 s awake penalty on every battery-powered gesture.
  lastUsbSeen=(fromProduct && !(deepWakeMask & (uint64_t(1)<<kSetupPin)))?millis()-tikdo::usbGraceMs:millis();
  if(fromReserve) {
    // No application start, no NVS writes and no display refresh on reserve polls.
    if(wakeCause==ESP_SLEEP_WAKEUP_TIMER)lastUsbSeen=millis()-tikdo::usbGraceMs;
    tikdo::epaperPowerOffBeforeWorker();tikdo::batteryBegin(true,false);initialBatterySample();
    enterReserve(false);return;
  }
  if(fromProduct) {
    timerBatteryOpportunity=wakeCause==ESP_SLEEP_WAKEUP_TIMER;
    deepWakeCode=tikdo::deepProbeCode(deepWakeMask,wakeCause==ESP_SLEEP_WAKEUP_TIMER);
    resumeMaintenance=true;
    session.clock.restoreMillis(wallMillis(),uptime());
  }
  // Held keys at a cold boot are disarmed until released; no diagnostic boot modes.
  if(!fromProduct) {
    pinMode(kSetupPin,INPUT_PULLUP);
    for(int pin:kButtonPins) pinMode(pin,INPUT_PULLUP);
  }
  if(Serial)Serial.printf("[PWR] R4.7 M09.5 retained + I2C gated | CPU %u MHz | reduced=%s\n",unsigned(getCpuFrequencyMhz()),reducedClock?"yes":"no");
  setenv("TZ",flipdo::BerlinTZ,1); tzset();
  setupService.networkApi=[](const std::string& path,const flipdo::Form& form,uint64_t now){return homeNetwork.handle(path,form,now);};
  flipdo::NetworkCredentials networkConfig;
  const bool networkLoaded=homeRadio.load(networkConfig);
  const auto remainingNetwork=fromProduct?tikdo::remainingMs(productRecord.networkDelayMs,productElapsedMs):0;
  // Even an expired NTP deadline is deferred until the first display update.
  auto netDiag=fromProduct?productRecord.networkDiagnostics:flipdo::NetworkDiagnostics{};
  if(fromProduct)netDiag.ageMs=tikdo::ageAfterSleep(netDiag.ageMs,productElapsedMs);
  storageReady=storage.begin("flipdo-dev",false);
  if(storageReady && storage.isKey("state")) {
    const auto size=storage.getBytesLength("state");
    if(size!=488) storageReady=false;
    else {
      std::vector<uint8_t> bytes(size);
      if(storage.getBytes("state",bytes.data(),size)!=size || !flipdo::decode(bytes,session.engine.state)) storageReady=false;
    }
    if(!storageReady) Serial.println("Gespeicherter Stand unlesbar: Schreibschutz aktiv. Kein automatisches Loeschen.");
  }
  if(fromProduct) {
    tikdo::batteryBeginRetained({productRecord.batteryShown,productRecord.batterySampled,
        tikdo::ageAfterSleep(productRecord.batteryAgeMs,productElapsedMs),
        {productRecord.batteryMv,productRecord.batterySampled,productRecord.risingSamples}});
    const bool sameState=storageReady && tikdo::snapshotHash(session.engine.state)==productRecord.stateHash;
    if(!sameState || !session.clock.valid()) {
      tikdo::epaperFastRelease(false);tikdo::epaperBegin();
      Serial.println("[EPD] product RTC/NVS mismatch; full recovery");
    } else if(!tikdo::epaperProductResume(tikdo::productView(productRecord),productRecord.partials)) {
      resumeMaintenance=false;enterService();Serial.println("[EPD] product resume failed; service/restart required");
    }
  } else {
    tikdo::epaperBegin();
    tikdo::batteryBegin(true,true);
    initialBatterySample();
    setupButton.begin(digitalRead(kSetupPin)==LOW,millis());
    for(size_t i=0;i<6;++i) {
      pinMode(kButtonPins[i],INPUT_PULLUP);
      buttons[i].begin(digitalRead(kButtonPins[i])==LOW,millis());
    }
  }
  if(tikdo::batteryHealthState().critical()) {enterReserve(true);return;}
  homeNetwork.begin(networkConfig,uptime(),networkLoaded,fromProduct?std::max<uint32_t>(1,remainingNetwork):0,
      fromProduct?tikdo::remainingMs(productRecord.networkOpportunityMs,productElapsedMs):UINT32_MAX,netDiag);
  if(Serial)Serial.println("GPIO-Test aktiv: A0..A5 = 18,17,16,15,14,8; Setup = 12. Nur gegen GND.");
  if(Serial)Serial.println("Async ePaper: Taster auch waehrend Refresh testen; Akku-Erprobung, produktiver Deep Sleep bei gueltiger Uhr.");
  if(Serial)Serial.println("battery: MAX17048; 6 h normal, on interaction if >=1 h old, 60 s low/invalid; manual battery");
  if(Serial)Serial.println("TikDo Firmware " TIKDO_VERSION " / TikDo ePaper integration / normal Deep Sleep (Light Sleep fallback)");
  if(Serial)Serial.println("display refresh: manueller kompletter Refresh");
  if(Serial)Serial.println("Netzwerkdiagnose ohne Passwortausgabe: network");
  if(Serial)Serial.println("Einrichtung: Setup 3 s; Wartung: Setup >=6 s und loslassen, oder service; sleep on beendet Wartung.");
  if(!fromProduct){process("help"); process("status");}
  if(!session.engine.configured()&&storageReady)portal.start(uptime());
  // The held Setup input is disarmed by begin(); releasing it is not an event.
  if(!serviceMode) {
    armSleep();
    if(Serial)Serial.println(sleepEnabled?"[PWR] Sleep auto-armed":"[PWR] GPIO wake configuration failed; sleep disabled");
  }
  lastActivity=millis();
}
void loop() {
  if(reserveMode){reserveLoop();return;}
  // The initial EXT1 gesture is sampled before any potentially blocking
  // maintenance. Keep polling while held; no radio/NVS/portal work on empty
  // capture passes. The usual event processing still owns all mutations.
  static uint32_t lastButtonPoll=0;
  static bool haveButtonPoll=false;
  static bool previousTraining=false;
  uint32_t buttonNow=millis();
  flipdo::ButtonEvent settingEvent=flipdo::ButtonEvent::None;
  std::array<flipdo::ButtonEvent,6> events{};
  const bool earlyPoll=wakeInputs.pending();
  const uint8_t wakeEventMask=earlyPoll?wakeInputs.mask:0;
  if(firstProductPoll && lastTaskWakeCycle==productCycles && lastTaskWakeCycle!=0)lastTaskWakePollMs=buttonNow;
  if(earlyPoll) {
    recordFollowupPoll(buttonNow);
    const auto mask=wakeInputs.mask;
    if(!firstProductPoll && haveButtonPoll) {
      const auto gap=uint32_t(buttonNow-lastButtonPoll);
      if(mask&0x3f)lastTaskWakeGap=std::max(lastTaskWakeGap,gap);
      // A truly unobserved gap must still not manufacture a long press.
      if(tikdo::buttonSampleGap(lastButtonPoll,buttonNow)) {
        lightWakePending=0;
        for(size_t i=0;i<6;++i)buttons[i].begin(digitalRead(kButtonPins[i])==LOW,buttonNow);
        setupButton.begin(digitalRead(kSetupPin)==LOW,buttonNow);
      }
    }
    firstProductPoll=false;haveButtonPoll=true;lastButtonPoll=buttonNow;
    settingEvent=wakeInputs.poll(setupButton,6,digitalRead(kSetupPin)==LOW,buttonNow);
    bool any=settingEvent!=flipdo::ButtonEvent::None;
    for(size_t i=0;i<6;++i) {
      events[i]=wakeInputs.poll(buttons[i],unsigned(i),digitalRead(kButtonPins[i])==LOW,buttonNow);
      if(events[i]!=flipdo::ButtonEvent::None) {
        any=true;
        if((mask&(1u<<i)) && (deepWakeMask&(uint64_t(1)<<kButtonPins[i]))) {
          lastTaskWakeKey=uint8_t(i+1);lastTaskWakeDuration=buttons[i].lastDurationMs();
          lastTaskWakeEvent=events[i]==flipdo::ButtonEvent::Long?2:1;
        }
      }
    }
    lastActivity=buttonNow;
    if(!any && wakeInputs.pending() && buttonNow<tikdo::wakeFastCaptureMs){delay(5);return;}
  }
  tikdo::batteryHostPresent(bool(Serial));
  if(tikdo::batteryHealthState().critical()) {enterReserve(true);return;}
  // Only automatic cycle transitions need a time preflight. Normal gestures
  // keep their display-first wake path. At a contested boundary, defer a
  // gesture rather than persist a speculative newer cycle before NTP answers.
  const auto guardNow=uptime();
  const bool dueTransition=!portal.running() &&
      session.engine.wouldUpdate(session.clock.local(guardNow));
  if(dueTransition && homeNetwork.opportunityBudgetMs(guardNow)==0)homeNetwork.requestOpportunity(guardNow);
  transitionGuard=dueTransition && homeNetwork.syncWindowActive(guardNow);
  if(transitionGuard)resumeMaintenance=false;
  if(!resumeMaintenance || portal.running())homeNetwork.loop(uptime(),portal.running());
  static uint32_t seenSync=0;
  if(homeNetwork.syncSequence()!=seenSync){
    seenSync=homeNetwork.syncSequence();
    Serial.printf("[NTP] sync | prior clock %s | correction %+lld ms\n",homeNetwork.syncHadClock()?"valid":"invalid",static_cast<long long>(homeNetwork.syncDeltaMs()));
  }
  const auto afterRadio=uptime();
  const bool dueAfterRadio=!portal.running() && session.engine.wouldUpdate(session.clock.local(afterRadio));
  if(dueAfterRadio && homeNetwork.opportunityBudgetMs(afterRadio)==0)homeNetwork.requestOpportunity(afterRadio);
  transitionGuard=dueAfterRadio && homeNetwork.syncWindowActive(afterRadio);
  if(transitionGuard)resumeMaintenance=false;
  portal.loop(uptime());
  if(!transitionGuard && session.tick(uptime())) {
    dirty=true; persist(); if(Serial)Serial.print(session.render(uptime()).c_str());
  }
  if(!transitionGuard && !deferredGestures.empty()) {
    for(const auto& command:deferredGestures)process(command);
    deferredGestures.clear();lastActivity=millis();
  }
  if(!transitionGuard && setupAfterGuard){setupAfterGuard=false;portal.start(uptime());}
  while(Serial.available()) {
    lastActivity=millis();
    const char c=static_cast<char>(Serial.read());
    if(c=='\r') continue;
    if(c=='\n') {
      if(overflow) Serial.println("Befehl zu lang; komplette Zeile verworfen.");
      else process(line);
      line.clear(); overflow=false;
    } else if(!overflow) {
      if(line.size()>=160) { overflow=true; line.clear(); }
      else line.push_back(c);
    }
  }
  if(!earlyPoll) {
    buttonNow=millis();
    if(!firstProductPoll && (!haveButtonPoll || tikdo::buttonSampleGap(lastButtonPoll,buttonNow))) {
      // Do not mistake a gesture spanning a blocking refresh for a long press.
      lightWakePending=0;
      for(size_t i=0;i<6;++i)buttons[i].begin(digitalRead(kButtonPins[i])==LOW,buttonNow);
      setupButton.begin(digitalRead(kSetupPin)==LOW,buttonNow);
    }
    firstProductPoll=false;
    haveButtonPoll=true;
    lastButtonPoll=buttonNow;
  }
  if(previousTraining!=setupService.training()) {
    // Never carry a held training press into a real task after finishing/expiry.
    for(size_t i=0;i<6;++i)buttons[i].begin(digitalRead(kButtonPins[i])==LOW,buttonNow);
    events={};
    lightWakePending=0;
    previousTraining=setupService.training();
  }
  if(!earlyPoll) {
    recordFollowupPoll(buttonNow);
    // Sample all inputs before portal/NVS actions that might block this loop.
    settingEvent=setupButton.sample(digitalRead(kSetupPin)==LOW,buttonNow);
    for(size_t i=0;i<6;++i)events[i]=buttons[i].sample(digitalRead(kButtonPins[i])==LOW,buttonNow,tikdo::taskPressDebounceMs);
  }
  if(!buttonsIdle() || settingEvent!=flipdo::ButtonEvent::None) lastActivity=buttonNow;
  for(auto event:events) if(event!=flipdo::ButtonEvent::None) lastActivity=buttonNow;
  if(settingEvent!=flipdo::ButtonEvent::None) {
    Serial.printf("Setup | GPIO %d | %lu ms\n",kSetupPin,static_cast<unsigned long>(setupButton.lastDurationMs()));
    if(setupButton.lastDurationMs()>=tikdo::serviceHoldMs)enterService();
    else if(setupButton.lastDurationMs()>=tikdo::setupHoldMs){if(transitionGuard)setupAfterGuard=true;else portal.start(uptime());}
    else tikdo::batteryRequest(); // short Setup explicitly requests a fresh reading
  }
  static uint32_t eventNumber=0;
  for(size_t i=0;i<6;++i) {
    const auto e=events[i];
    if(e!=flipdo::ButtonEvent::None) {
      // Only a known wake-source key gets a definite wake attribution.
      // Other events are awake/unattributed, not proof of continuous activity.
      const uint8_t bit=uint8_t(1u<<i);
      const auto origin=tikdo::gestureOrigin(bool(wakeEventMask&bit),
          bool(deepWakeMask&(uint64_t(1)<<kButtonPins[i])),bool(lightWakePending&bit));
      sleepTrace.noteTask(uint8_t(i+1),e==flipdo::ButtonEvent::Long?2:1,origin,
                          buttons[i].lastDurationMs(),productCycles,
                          tikdo::epochSeconds(session.clock.utcMillis(uptime())),buttonNow);
      lightWakePending&=uint8_t(~bit);
      if(trackFollowup){++followupEvents;followupKeys|=uint8_t(1u<<i);}
      ++eventNumber;
      const auto commandStarted=millis();
      if(Serial)Serial.printf("Taste %u | GPIO %d | %s | %lu ms | Ereignis %lu | t=%lu ms\n",
        static_cast<unsigned>(i+1),kButtonPins[i],e==flipdo::ButtonEvent::Long?"LANG":"KURZ",
        static_cast<unsigned long>(buttons[i].lastDurationMs()),
        static_cast<unsigned long>(eventNumber),static_cast<unsigned long>(millis()));
      if(setupService.trainingButton(i,e==flipdo::ButtonEvent::Long)){if(Serial)Serial.println("Separate Testaufgabe aktualisiert. Echte Aufgaben unveraendert.");}
      else {
        process(std::string(e==flipdo::ButtonEvent::Long?"hold ":"press ")+std::to_string(i+1));
        batteryOpportunity=true;networkOpportunity=true;
      }
      if(trackFollowup)followupMaxCommand=std::max(followupMaxCommand,uint32_t(millis()-commandStarted));
    }
    if(buttons[i].idle())lightWakePending&=uint8_t(~(1u<<i));
  }
  // Re-read the authoritative state after serial commands, portal and clock updates.
  static uint64_t nextDisplayPoll=0;
  static uint32_t lastClockRevision=0;
  if(!resumeMaintenance){
    // A due NTP/timer wake is also an opportunity for a stale battery sample.
    // Never force an extra wake solely to guess a charging state.
    if(timerBatteryOpportunity){tikdo::batteryRequestIfStale();timerBatteryOpportunity=false;}
    if(tikdo::batterySleepBudgetMs()==0)networkOpportunity=true;
    tikdo::batteryLoop();
    if(tikdo::batteryHealthState().critical()) {enterReserve(true);return;}
  }
  const auto displayNow=uptime();
  const bool published=!transitionGuard && displayNow>=nextDisplayPoll;
  if(published) {
    nextDisplayPoll=displayNow+20;
    const auto clockRevision=session.clock.adjustmentRevision();
    const bool full=clockRevision!=lastClockRevision;
    const auto publishStarted=millis();
    auto view=tikdo::makeDisplayView(session.engine, session.clock.local(displayNow),
                                              storageReady, dirty, portal.running(), setupService.training(),
                                              tikdo::batteryDisplayPercent(),tikdo::batteryHealthState());
    if(view.setup) view.setupKey=portal.displayKey();
    tikdo::epaperUpdate(view,full);
    if(trackFollowup)followupMaxPublish=std::max(followupMaxPublish,uint32_t(millis()-publishStarted));
    lastClockRevision=clockRevision;
  }
  if(resumeMaintenance && published && buttonsIdle() &&
     (tikdo::epaperSleepReady() || uint32_t(millis()-lastActivity)>=10000u))resumeMaintenance=false;
  // Opportunistic battery maintenance only after the display has finished.
  if(batteryOpportunity && published && tikdo::epaperSleepReady()) {
    tikdo::batteryRequestIfStale();batteryOpportunity=false;
  }
  // Opportunistic NTP only after the actual displayed snapshot is ready.
  // Preflight also runs on timer wake before the predicted change.
  if(published && !resumeMaintenance && !portal.running() && buttonsIdle() && tikdo::epaperSleepReady()) {
    const auto now=uptime();
    if(homeNetwork.opportunityBudgetMs(now)==0 &&
       (networkOpportunity || (session.clock.valid() && tikdo::productScheduleMs(session,now,tikdo::ntpPreflightLeadMs+1)<=tikdo::ntpPreflightLeadMs)))
      homeNetwork.requestOpportunity(now);
    networkOpportunity=false;
  }
  // Only after publishing the newest snapshot (including any battery result).
  // No other task publishes display work; the worker's readiness is mutex-protected.
  const bool usbBusy=usbGuard();
  if(sleepEnabled && published) {
    const auto now=uptime();
    tikdo::SleepGate gate;
    gate.enabled=true;gate.usb=usbBusy;gate.portal=portal.running();gate.dirty=dirty || !storageReady;
    gate.buttonsIdle=buttonsIdle();gate.displayIdle=tikdo::epaperSleepReady();
    gate.radioIdle=homeRadio.radioIdle();gate.serialIdle=line.empty()&&!overflow&&!Serial.available();
    gate.idleMs=uint32_t(millis()-lastActivity);
    const auto batteryMs=tikdo::batterySleepBudgetMs();
    const auto networkMs=homeNetwork.sleepBudgetMs(now);
    const auto clockMs=session.clock.untilNextMinuteMs(now);
    const bool product=productDeepEnabled && session.clock.valid() && session.engine.configured();
    // The existing Light Sleep remains a fallback for invalid time, explicit Light Sleep requests,
    // and failed retained-state preparation. No deep sleep with dirty state.
    const bool batteryReady=tikdo::batteryDeepReady();
    auto deepBlock=tikdo::initialDeepBlock(gate,product,resumeMaintenance,batteryReady);
    if(product && !resumeMaintenance && batteryReady) {
      const auto deepNet=homeNetwork.deepSleepBudgetMs(now);
      const auto candidate=tikdo::productSleepDuration(gate,batteryMs,deepNet,tikdo::productMaxSleepMs);
      if(deepBlock==tikdo::DeepBlock::None && !candidate)deepBlock=tikdo::DeepBlock::Budget;
      if(candidate) {
        const auto schedule=tikdo::productScheduleMs(session,now,candidate);
        const auto wakeSchedule=tikdo::preflightWakeMs(schedule,candidate,homeNetwork.opportunityBudgetMs(now));
        const auto deepDuration=tikdo::productSleepDuration(gate,batteryMs,deepNet,wakeSchedule);
        deepBlock=deepDuration?tikdo::DeepBlock::SnapshotOrBoundary:tikdo::DeepBlock::Schedule;
        tikdo::DisplayView shown;unsigned partials=0;
        if(deepDuration && tikdo::epaperProductSnapshot(shown,partials) && rawButtonsReleased() && !usbGuard()) {
          deepBlock=tikdo::DeepBlock::RetainedRecord;
          const auto capture=uptime();const int64_t wall=session.clock.utcMillis(capture);
          const auto netRemaining=homeNetwork.deepSleepBudgetMs(capture);
          if(tikdo::packProduct(productRecord,shown,partials,wall,tikdo::batteryResumeState(),netRemaining,
                                 tikdo::snapshotHash(session.engine.state),homeNetwork.opportunityBudgetMs(capture),homeNetwork.diagnostics(capture))) {
            deepBlock=tikdo::DeepBlock::ClockOrTimer;
            timeval tv{};tv.tv_sec=wall/1000;tv.tv_usec=(wall%1000)*1000;
            const auto preparation=uptime()-now;
            if(preparation+tikdo::sleepMinMs<deepDuration && settimeofday(&tv,nullptr)==0 &&
               esp_sleep_enable_timer_wakeup(uint64_t(deepDuration-preparation)*1000ULL)==ESP_OK) {
              esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);
              ++productCycles;
              bool lost=false;
              if(!armProductDeepSleep(&lost)) {
                sleepTrace.lastDeepBlock=tikdo::DeepBlock::ArmRejected;
                ++sleepTrace.deepArmReject;
                --productCycles;
                if(lost){tikdo::epaperRecoverLostPanel();enterService();}
                else if(!configureSleepWake())enterService();
                lastActivity=millis();
                return;
              }
            }
          }
        }
      }
    }
    if(!usbBusy && gate.idleMs>=tikdo::sleepIdleMs && sleepTrace.lastDeepBlock!=deepBlock)
      sleepTrace.lastDeepBlock=deepBlock;
    const auto duration=tikdo::sleepDuration(gate,batteryMs,networkMs,clockMs);
    sleepBlock=gate.usb?"USB":gate.portal?"setup":gate.dirty?"storage":!gate.buttonsIdle?"button":!gate.displayIdle?"display":!gate.radioIdle?"radio":!gate.serialIdle?"serial":gate.idleMs<tikdo::sleepIdleMs?"idle delay":!duration?"maintenance":"ready";
    if(duration && rawButtonsReleased() && !usbGuard() && !Serial.available()) {
      const auto timerResult=esp_sleep_enable_timer_wakeup(uint64_t(duration)*1000);
      if(timerResult==ESP_OK) {
        const auto start=esp_timer_get_time();
        const auto result=esp_light_sleep_start();
        const auto end=esp_timer_get_time();
        // Sample immediately after wake, before network/NVS/logging. Sleep was
        // only allowed with all debouncers armed and released. Do NOT begin()
        // with a held wake button: that would deliberately disarm the gesture.
        const uint32_t wakeNow=millis();
        uint8_t lowMask=0;
        for(size_t i=0;i<6;++i) {
          const bool down=digitalRead(kButtonPins[i])==LOW;
          if(down)lowMask|=uint8_t(1u<<i);
          buttons[i].sample(down,wakeNow,tikdo::taskPressDebounceMs);
        }
        setupButton.sample(digitalRead(kSetupPin)==LOW,wakeNow);
        lastButtonPoll=wakeNow;
        if(result==ESP_OK) {
          ++sleepCount; if(end>start) sleptUs+=uint64_t(end-start);
          const auto cause=esp_sleep_get_wakeup_cause();
          lightWakePending=cause==ESP_SLEEP_WAKEUP_GPIO?lowMask:0;
          sleepTrace.noteLight(cause==ESP_SLEEP_WAKEUP_GPIO,cause==ESP_SLEEP_WAKEUP_TIMER,
              end>start?uint32_t((end-start)/1000):0,deepBlock,uint32_t(cause),
              tikdo::epochSeconds(session.clock.utcMillis(uptime())));
          if(cause==ESP_SLEEP_WAKEUP_GPIO) {++gpioWakes;lastActivity=wakeNow;}
          if(cause==ESP_SLEEP_WAKEUP_TIMER) ++timerWakes;
          if(!buttonsIdle()) lastActivity=wakeNow;
          sleepBlock="woke";
        } else {
          // A button at the sleep boundary may cause a normal rejection.
          // Keep the sampled gesture; back off rather than spin.
          lastActivity=wakeNow;
          sleepBlock="sleep rejected/error";
          lightWakePending=0;++sleepTrace.lightReject;
          if(result!=ESP_ERR_SLEEP_REJECT) {sleepEnabled=false;Serial.printf("[PWR] sleep error %d; disabled\n",int(result));}
        }
        return;
      }
      sleepEnabled=false;sleepBlock="timer config failed";Serial.println("[PWR] timer setup failed; sleep disabled");
    }
  }
  delay(5);
}
