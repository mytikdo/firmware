#include "TikDoEpaper.hpp"
#include <Arduino.h>
#include <SPI.h>
#include <driver/gpio.h>
#include <new>
#include <GxEPD2_BW.h>
#include "TikDoText.hpp"
#include "board_config.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>
#include "TikDoRefreshPlan.hpp"
#ifndef ARDUINO_ADAFRUIT_FEATHER_ESP32S3
#error TikDo requires the tested Adafruit Feather ESP32-S3.
#endif

namespace tikdo {
namespace {
constexpr int PWR=11, CS=10, DC=9, RST=6, BUSY=5, CLK=36, MOSI=35;
constexpr int outputs[]={CS,DC,RST,CLK,MOSI};
constexpr bool noDisplayCollision() {
    constexpr int pins[]={PWR,CS,DC,RST,BUSY,CLK,MOSI};
    for(int pin:pins) {
        if(pin==kSetupPin)return false;
        for(int button:kButtonPins)if(pin==button)return false;
    }
    return true;
}
static_assert(noDisplayCollision(), "Button and display pins overlap");
constexpr int rotation=3, margin=layoutLeft, boxSize=refreshBoxSize, boxX=refreshBoxX;
constexpr int textWidth=376, bottom=refreshBottom;
static_assert(boxX==refreshBoxX && boxSize==refreshBoxSize,"Refresh geometry must match renderer");
using Panel=GxEPD2_750_GDEY075T7;
using Canvas=GxEPD2_BW<Panel,80>;
Canvas display(Panel(CS,DC,RST,BUSY));
// Only the worker accesses SPI and the display. The mailbox owns a snapshot.
SemaphoreHandle_t mailboxLock=nullptr;
TaskHandle_t workerHandle=nullptr;
RefreshMailbox mailbox;
// Protected by mailboxLock. Main loop is the only publisher.
bool displaySleepReady=false;
bool chargeAttempted=false,chargeSucceeded=false;
// Written before creating the worker, never changed while it runs.
bool retainedSeed=false;
DisplayView fastSeed;
unsigned fastSeedPartials=0,displayPartials=0;

void powerOff() {
    for(int pin:outputs) {pinMode(pin,OUTPUT); digitalWrite(pin,LOW);}
    pinMode(BUSY,INPUT); digitalWrite(PWR,LOW);
}
void powerOn() {
    digitalWrite(PWR,HIGH); delay(200);
    pinMode(CS,OUTPUT); digitalWrite(CS,HIGH); pinMode(BUSY,INPUT);
    SPI.begin(CLK,-1,MOSI,CS);
}
// Small text never falls back to the large task fonts.
void secondary(const std::string& value,int x,int centerY,int width,bool right=false) {
    text::drawSecondary(display,value.c_str(),x,centerY,width,GxEPD_BLACK,right);
}
float distanceSquared(float px,float py,float ax,float ay,float bx,float by) {
    float vx=bx-ax, vy=by-ay;
    float t=((px-ax)*vx+(py-ay)*vy)/(vx*vx+vy*vy);
    if(t<0)t=0;
    if(t>1)t=1;
    float dx=px-ax-t*vx,dy=py-ay-t*vy;
    return dx*dx+dy*dy;
}
void statusBox(flipdo::Status status,int y) {
    if(status==flipdo::Status::Empty)return;
    display.fillRoundRect(boxX,y,boxSize,boxSize,4,GxEPD_BLACK);
    if(status!=flipdo::Status::Done) {
        display.fillRoundRect(boxX+2,y+2,boxSize-4,boxSize-4,2,GxEPD_WHITE);
        if(status==flipdo::Status::NotDue) display.fillRect(boxX+10,y+17,16,2,GxEPD_BLACK);
        else if(status==flipdo::Status::ClockUnknown) text::drawTask(display,"?",boxX+8,y+18,24,GxEPD_BLACK);
        return;
    }
    constexpr float r=boxSize*.073f;
    for(int py=0;py<boxSize;++py) for(int px=0;px<boxSize;++px) {
        float a=distanceSquared(px+.5f,py+.5f,boxSize*.25f,boxSize*.50f,boxSize*.43f,boxSize*.68f);
        float b=distanceSquared(px+.5f,py+.5f,boxSize*.43f,boxSize*.68f,boxSize*.76f,boxSize*.29f);
        if(a<=r*r||b<=r*r) display.drawPixel(boxX+px,y+py,GxEPD_WHITE);
    }
}
bool intersects(const RefreshRegion* region,int x,int y,int w,int h) {
    return !region || (x<region->x+region->w && region->x<x+w && y<region->y+region->h && region->y<y+h);
}
void draw(const DisplayView& view,const RefreshRegion* region=nullptr) {
    display.fillScreen(GxEPD_WHITE);
    if(view.chargeScreen) {
        text::drawTask(display,"TikDo",margin,27,240,GxEPD_BLACK);
        display.drawRoundRect(172-layoutShiftX,225,124,62,7,GxEPD_BLACK);
        display.drawRoundRect(173-layoutShiftX,226,122,60,6,GxEPD_BLACK);
        display.fillRect(298-layoutShiftX,244,10,24,GxEPD_BLACK);
        display.fillRect(180-layoutShiftX,233,10,46,GxEPD_BLACK);
        auto centered=[&](const char* s,int y,bool small){
            const auto l=small?text::layoutSecondary(s,432):text::layout(s,432);
            text::drawLayout(display,s,l,layoutCenter-l.extents.width()/2,y,GxEPD_BLACK);
        };
        centered("Akku leer.",355,false);
        centered("Bitte TikDo aufladen.",420,true);
        centered(view.chargeStorageOk?"Deine Aufgaben bleiben":"Speicher prüfen.",500,true);
        if(view.chargeStorageOk)centered("gespeichert.",528,true);
        return;
    }
    for(size_t i=0;i<view.rows.size();++i) {
        const auto& row=view.rows[i];
        const int rowTop=taskRowTop(i);
        const int rowBottom=taskRowTop(i+1);
        if(!intersects(region,0,rowTop,480,rowBottom-rowTop+1))continue;
        if(row.status!=flipdo::Status::Empty) {
            const int mid=taskRowMid(i);
            const bool hasDetail=!row.nextStart.empty();
            if(intersects(region,margin,rowTop,textWidth,rowBottom-rowTop)) {
                text::drawTask(display,row.name.c_str(),margin,hasDetail?mid-15:mid,textWidth,GxEPD_BLACK);
                if(hasDetail) secondary(row.nextStart,margin,mid+23,textWidth);
            }
            if(intersects(region,boxX,mid-boxSize/2,boxSize,boxSize))statusBox(row.status,mid-boxSize/2);
        }
        if(intersects(region,margin,rowBottom,layoutRight-layoutLeft,1))display.drawFastHLine(margin,rowBottom,layoutRight-layoutLeft,GxEPD_BLACK);
    }
    if(intersects(region,0,bottom+1,refreshBatteryRight,800-bottom-1)) {
        const int cy=view.setup?754:footerCenterY;
        const int y=cy-10;
        display.drawRoundRect(margin,y,32,20,3,GxEPD_BLACK);
        display.fillRect(margin+33,y+6,3,8,GxEPD_BLACK);
        if(view.batteryPercent==batteryUnknown) {
            secondary("?",margin+8,cy,18);
            secondary("-- %",margin+45,cy,refreshBatteryRight-margin-45);
        } else {
            const int fill=(24*view.batteryPercent+50)/100;
            if(view.chargeTrend) {
                // Outline plus solid lightning bolt, no animation on ePaper.
                display.fillTriangle(margin+18,y+2,margin+10,y+11,margin+18,y+11,GxEPD_BLACK);
                display.fillTriangle(margin+18,y+8,margin+24,y+8,margin+14,y+18,GxEPD_BLACK);
            } else if(fill>0) display.fillRect(margin+4,y+4,fill,12,GxEPD_BLACK);
            char label[8];
            std::snprintf(label,sizeof(label),"%d %%",view.batteryPercent);
            secondary(label,margin+45,cy,refreshBatteryRight-margin-45);
        }
    }
    if(intersects(region,refreshBatteryRight,bottom+1,480-refreshBatteryRight,800-bottom-1)) {
        const int cy=view.setup?754:footerCenterY;
        if(view.footerIsDate && !view.setup) {
            // Normal status bar: battery, centered brand, compact date.
            const auto brand=text::layoutSecondary("TikDo",120);
            text::drawLayout(display,"TikDo",brand,layoutCenter-brand.extents.width()/2,cy,GxEPD_BLACK);
            secondary(view.footer,footerDateLeft,cy,layoutRight-footerDateLeft,true);
        } else {
            // Warnings take precedence over branding; preserve the full message.
            constexpr int footerX=refreshBatteryRight+8;
            secondary(view.footer,footerX,cy,layoutRight-footerX,view.footerIsDate);
        }
    }
    // Setup remains an exceptional two-line status area so that its address
    // and any storage/clock/battery warning remain legible simultaneously.
    if(view.setup && intersects(region,0,772,480,28)) {
        char label[48];
        std::snprintf(label,sizeof(label),"%s  PW: %.12s",
                      view.training?"Tastentest":"192.168.4.1",view.setupKey.data());
        const auto l=text::layoutSecondary(label,432);
        text::drawLayout(display,label,l,layoutCenter-l.extents.width()/2,786,GxEPD_BLACK);
    }
}
bool powered=false, uncertain=false;
uint32_t operationStarted=0;
void busyWait(const void*) {
    // GxEPD2 1.6.4 reports timeouts in Serial only. Invalidate the baseline
    // conservatively for long BUSY waits; not a positive image verification.
    if(uint32_t(millis()-operationStarted)>=8000) uncertain=true;
    delay(1);
}
void startPanel() {
    // Recover a real reset-capable driver after a lost retained baseline.
    display.~Canvas();new (&display) Canvas(Panel(CS,DC,RST,BUSY));
    powerOn();
    display.epd2.selectSPI(SPI,SPISettings(4000000,MSBFIRST,SPI_MODE0));
    // Avoid reinitializing Serial from a second task.
    display.init(0,true,2,false);
    display.setRotation(rotation);
    display.epd2.setBusyCallback(busyWait,nullptr);
    powered=true;
}
void stopPanel() {
    SPI.end(); powerOff(); powered=false;
}
bool refresh(const DisplayView& view,bool full,const RefreshRegion& region) {
    operationStarted=millis(); uncertain=false;
    if(!powered) startPanel();
    if(full) {
        if(Serial)Serial.println("[EPD] FULL SCREEN start");
        display.setFullWindow();
    } else {
        if(Serial)Serial.printf("[EPD] PARTIAL start x=%d y=%d w=%d h=%d\n",region.x,region.y,region.w,region.h);
        display.setPartialWindow(region.x,region.y,region.w,region.h);
    }
    display.firstPage();
    do {draw(view,full?nullptr:&region);} while(display.nextPage());
    // HV OFF, controller logic supply retained for differential refresh.
    display.powerOff();
    const uint32_t elapsed=millis()-operationStarted;
    if(uncertain || elapsed>=8000 || digitalRead(BUSY)==LOW) {
        if(Serial)Serial.println("[EPD] uncertain refresh; controller power cut; next request will use full screen");
        stopPanel();return false;
    }
    if(view.chargeScreen) {
        // Controller RAM is no longer a valid differential baseline.
        stopPanel();
    }
    if(Serial)Serial.printf("[EPD] %s done %lu ms | driver voltages OFF, PWR %s\n",full?"FULL SCREEN":"PARTIAL",static_cast<unsigned long>(millis()-operationStarted),powered?"retained":"LOW");
    return true;
}
void displayWorker(void*) {
    DisplayView last=retainedSeed?fastSeed:DisplayView{}, target;
    bool haveLast=retainedSeed;
    unsigned partials=retainedSeed?fastSeedPartials:0;
    uint32_t lastRefresh=millis();
    for(;;) {
        ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(50));
        bool work=false,force=false;
        xSemaphoreTake(mailboxLock,portMAX_DELAY);
        work=mailbox.take(target,force);
        // Claim work before releasing the mutex; never advertise idle during SPI.
        const bool idleCleanup=haveLast && cleanupDue(partials,lastRefresh,millis());
        if(work || idleCleanup) displaySleepReady=false;
        xSemaphoreGive(mailboxLock);
        const bool changed=work && (!haveLast || target!=last);
        if(!changed && !force && !idleCleanup) {
            xSemaphoreTake(mailboxLock,portMAX_DELAY);
            displayPartials=partials;
            displaySleepReady=haveLast && partials<maxPartialRefreshes;
            xSemaphoreGive(mailboxLock);
            continue;
        }
        if(!work) target=last;
        const bool full=target.chargeScreen || last.chargeScreen || energyFullRefresh(haveLast,powered,force,partials,maxPartialRefreshes);
        const auto region=changedRegion(last,target);
        if(!full && region.empty()) {
            xSemaphoreTake(mailboxLock,portMAX_DELAY);
            displayPartials=partials;
            displaySleepReady=haveLast && partials<maxPartialRefreshes;
            xSemaphoreGive(mailboxLock);
            continue;
        }
        bool ok=false;
        if(target.chargeScreen && target.chargeSkipRefresh) {
            // Supply too low to attempt one more HV refresh; keep last image.
            stopPanel();if(Serial)Serial.println("[EPD] reserve: last refresh skipped, voltage too low");
        } else ok=refresh(target,full,region);
        if(ok) {
            last=target;haveLast=true;
            if(full) partials=0;else ++partials;
        } else {
            haveLast=false;partials=0;
        }
        lastRefresh=millis();
        xSemaphoreTake(mailboxLock,portMAX_DELAY);
        displayPartials=partials;
        if(target.chargeScreen){chargeAttempted=true;chargeSucceeded=ok;}
        displaySleepReady=haveLast && partials<maxPartialRefreshes;
        xSemaphoreGive(mailboxLock);
    }
}
// Keep supply, reset and chip select asserted HIGH, SPI quiet. In the
// product path even the low SPI outputs are held across sleep.
constexpr int fastPins[]={PWR,CS,RST,DC,CLK,MOSI};
constexpr int fastLevels[]={HIGH,HIGH,HIGH,HIGH,LOW,LOW};
void fastPinLevels(bool retain) {
    for(size_t i=0;i<sizeof(fastPins)/sizeof(fastPins[0]);++i) {
        const int pin=fastPins[i], level=retain?fastLevels[i]:LOW;
        gpio_set_level(static_cast<gpio_num_t>(pin),level);
        pinMode(pin,OUTPUT);
        digitalWrite(pin,level);
    }
}
} // namespace
void epaperFastRelease(bool retain) {
    // Preload output latches before releasing individual holds. Called at
    // setup entry, before the global deep-sleep hold is released.
    fastPinLevels(retain);
    for(int pin:fastPins) gpio_hold_dis(static_cast<gpio_num_t>(pin));
    pinMode(BUSY,INPUT);
}
void epaperFastResumeAfterHold() {
    // Only on a rejected sleep attempt with the worker idle, while
    // PWR/RST were held HIGH throughout. No new driver init or reset.
    epaperFastRelease(true);
    SPI.begin(CLK,-1,MOSI,CS);
    display.epd2.selectSPI(SPI,SPISettings(4000000,MSBFIRST,SPI_MODE0));
}
bool epaperFastHold() {
    SPI.end();
    fastPinLevels(true);
    for(int pin:fastPins) {
        if(gpio_hold_en(static_cast<gpio_num_t>(pin))!=ESP_OK) {
            epaperFastRelease(false);
            return false;
        }
    }
    return true;
}
void epaperPowerOffBeforeWorker() {
    pinMode(PWR,OUTPUT);digitalWrite(PWR,LOW);powerOff();
}
static void startWorker() {
    mailboxLock=xSemaphoreCreateMutex();
    if(mailboxLock) {
#if CONFIG_FREERTOS_UNICORE
        const auto created=xTaskCreate(displayWorker,"tikdo-epd",8192,nullptr,1,&workerHandle);
#else
        const auto created=xTaskCreatePinnedToCore(displayWorker,"tikdo-epd",8192,nullptr,1,&workerHandle,1-xPortGetCoreID());
#endif
        if(created!=pdPASS) workerHandle=nullptr;
    }
    if(!workerHandle) Serial.println("[EPD] worker allocation failed; display disabled");
}
void epaperBegin() {
    epaperPowerOffBeforeWorker();
    startWorker();
}
bool epaperProductResume(const DisplayView& seed,unsigned partials) {
    if(workerHandle || partials>=maxPartialRefreshes)return false;
    fastSeed=seed;
    // Same proven R4.2 reattachment, without pulsing panel RESET.
    display.~Canvas();
    new (&display) Canvas(Panel(CS,DC,-1,BUSY));
    SPI.begin(CLK,-1,MOSI,CS);
    display.epd2.selectSPI(SPI,SPISettings(4000000,MSBFIRST,SPI_MODE0));
    display.init(0,false,2,false);
    display.setRotation(rotation);
    display.epd2.setBusyCallback(busyWait,nullptr);
    powered=true;
    retainedSeed=true;
    mailbox.publish(seed); // seeded image, no extra refresh
    mailbox.changed=false;
    fastSeedPartials=partials;
    displayPartials=partials;
    displaySleepReady=true;
    startWorker();
    return workerHandle!=nullptr;
}
bool epaperProductSnapshot(DisplayView& view,unsigned& partials) {
    if(!workerHandle)return false;
    xSemaphoreTake(mailboxLock,portMAX_DELAY);
    const bool ready=displaySleepReady && mailbox.present && !mailbox.changed && !mailbox.forced;
    if(ready){view=mailbox.latest;partials=displayPartials;}
    xSemaphoreGive(mailboxLock);
    return ready;
}
void epaperRecoverLostPanel() {
    // Caller has already obtained an idle snapshot (no worker SPI activity).
    if(!workerHandle)return;
    xSemaphoreTake(mailboxLock,portMAX_DELAY);
    powered=false;displaySleepReady=false;mailbox.force();
    xSemaphoreGive(mailboxLock);xTaskNotifyGive(workerHandle);
}
bool epaperChargeFinished(bool& success) {
    if(!workerHandle){stopPanel();success=false;return true;}
    xSemaphoreTake(mailboxLock,portMAX_DELAY);
    const bool finished=chargeAttempted;success=chargeSucceeded;
    xSemaphoreGive(mailboxLock);return finished;
}
bool epaperSleepReady() {
    if(!workerHandle) return false;
    xSemaphoreTake(mailboxLock,portMAX_DELAY);
    const bool ready=displaySleepReady && !mailbox.changed && !mailbox.forced;
    xSemaphoreGive(mailboxLock);
    return ready;
}
void epaperForceRefresh() {
    if(!workerHandle)return;
    xSemaphoreTake(mailboxLock,portMAX_DELAY);mailbox.force();xSemaphoreGive(mailboxLock);
    xTaskNotifyGive(workerHandle);
}
void epaperUpdate(const DisplayView& view,bool forceRefresh) {
    if(!workerHandle)return;
    bool notify=false;
    xSemaphoreTake(mailboxLock,portMAX_DELAY);
    notify=mailbox.publish(view,forceRefresh);
    xSemaphoreGive(mailboxLock);
    if(notify)xTaskNotifyGive(workerHandle);
}
} // namespace tikdo
