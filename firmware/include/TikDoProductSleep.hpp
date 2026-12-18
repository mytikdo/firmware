#pragma once
#include "TikDoRefreshPlan.hpp"
#include <FlipDoNetwork.hpp>
#include "TikDoSleepPolicy.hpp"
#include <cstring>
#include <cstddef>
#include <type_traits>
namespace tikdo {
constexpr uint32_t productCookie=0x544B5038u; // P002 footer/offset changed: never reuse an old framebuffer
constexpr uint32_t ntpPreflightLeadMs=300000u;
constexpr uint32_t productMaxSleepMs=6u*60u*60u*1000u;
constexpr uint32_t productMaxElapsedMs=productMaxSleepMs+120000u;
struct RetainedRow { char name[64], detail[48]; uint8_t status; };
struct ProductRecord {
    int64_t wallMs;
    uint32_t batteryAgeMs, networkDelayMs, networkOpportunityMs, partials, stateHash;
    int32_t batteryShown,batterySampled;
    int32_t batteryMv;
    uint8_t risingSamples,batteryWarning,chargeTrend;
    flipdo::NetworkDiagnostics networkDiagnostics;
    RetainedRow rows[flipdo::TaskCount];
    char footer[64];
    uint8_t footerIsDate;
    uint32_t checksum;
};
static_assert(std::is_trivially_copyable<ProductRecord>::value,"RTC must contain only values");
inline uint32_t bytesHash(const void* ptr,size_t size) {
    const auto* b=static_cast<const unsigned char*>(ptr);uint32_t h=2166136261u;
    for(size_t i=0;i<size;++i){h^=b[i];h*=16777619u;}return h;
}
inline uint32_t snapshotHash(const flipdo::Snapshot& state) {
    const auto b=flipdo::encode(state);return bytesHash(b.data(),b.size());
}
template<size_t N> inline bool putText(char (&out)[N],const std::string& s) {
    if(s.size()>=N || s.find('\0')!=std::string::npos)return false;
    std::memcpy(out,s.data(),s.size());out[s.size()]=0;return true;
}
template<size_t N> inline bool textValid(const char (&in)[N]) {return std::memchr(in,0,N)!=nullptr;}
inline bool packProduct(ProductRecord& r,const DisplayView& v,unsigned partials,int64_t wallMs,
                        BatteryResume b,uint32_t netDelay,uint32_t stateHash,uint32_t opportunityDelay=UINT32_MAX,flipdo::NetworkDiagnostics diagnostics={}) {
    std::memset(&r,0,sizeof(r));
    if(v.setup || v.training || v.chargeScreen || partials>=maxPartialRefreshes || wallMs<946684800000LL || wallMs>2145916799999LL ||
       v.batteryPercent!=b.shown || v.chargeTrend!=b.health.rising() || v.batteryWarning!=b.health.warning() || b.shown< -1 || b.shown>100 || b.sampled< -1 || b.sampled>100)return false;
    r.wallMs=wallMs;r.batteryAgeMs=b.ageMs;r.networkDelayMs=netDelay;r.networkOpportunityMs=opportunityDelay;r.networkDiagnostics=diagnostics;r.partials=partials;r.stateHash=stateHash;
    r.batteryShown=b.shown;r.batterySampled=b.sampled;r.footerIsDate=v.footerIsDate;
    r.batteryMv=b.health.mv;r.risingSamples=b.health.risingSamples;r.batteryWarning=v.batteryWarning;r.chargeTrend=v.chargeTrend;
    if(!putText(r.footer,v.footer))return false;
    for(size_t i=0;i<v.rows.size();++i) {
        if(!putText(r.rows[i].name,v.rows[i].name)||!putText(r.rows[i].detail,v.rows[i].nextStart))return false;
        r.rows[i].status=uint8_t(v.rows[i].status);
    }
    r.checksum=bytesHash(&r,offsetof(ProductRecord,checksum));return true;
}
inline bool validProduct(const ProductRecord& r) {
    if(r.checksum!=bytesHash(&r,offsetof(ProductRecord,checksum)) || r.partials>=maxPartialRefreshes ||
       r.wallMs<946684800000LL || r.wallMs>2145916799999LL || r.footerIsDate>1 ||
       r.networkDiagnostics.priorClock>1 || r.risingSamples>2 || r.batteryWarning>1 || r.chargeTrend>1 || r.batteryMv<0 || r.batteryMv>5120 ||
       (r.networkDiagnostics.epoch!=0 && (r.networkDiagnostics.epoch<946684800LL || r.networkDiagnostics.epoch>2145916799LL)) ||
       r.batteryShown< -1 || r.batteryShown>100 || r.batterySampled< -1 || r.batterySampled>100 || !textValid(r.footer))return false;
    for(const auto& row:r.rows)if(row.status>uint8_t(flipdo::Status::Done) || !textValid(row.name) || !textValid(row.detail))return false;
    return true;
}
inline DisplayView productView(const ProductRecord& r) {
    DisplayView v;v.footer=r.footer;v.footerIsDate=r.footerIsDate;v.batteryPercent=r.batteryShown;v.batteryWarning=r.batteryWarning;v.chargeTrend=r.chargeTrend;
    for(size_t i=0;i<v.rows.size();++i){v.rows[i].name=r.rows[i].name;v.rows[i].nextStart=r.rows[i].detail;v.rows[i].status=flipdo::Status(r.rows[i].status);}
    return v;
}
inline bool productElapsed(const ProductRecord& r,int64_t now,uint32_t& elapsed) {
    if(now<r.wallMs || now-r.wallMs>productMaxElapsedMs || now>2145916799999LL)return false;
    elapsed=uint32_t(now-r.wallMs);return true;
}
constexpr uint32_t remainingMs(uint32_t delay,uint32_t elapsed) {return delay==UINT32_MAX?delay:elapsed>=delay?0:delay-elapsed;}
constexpr uint32_t ageAfterSleep(uint32_t age,uint32_t elapsed) {return age>UINT32_MAX-elapsed?UINT32_MAX:age+elapsed;}
// Wake at local date change or the first real transition of the current engine.
// Scan UTC minute boundaries (DST-safe); 6 h bounded by battery maintenance.
inline uint32_t productScheduleMs(const flipdo::Session& session,uint64_t now,uint32_t horizon) {
    const auto current=session.clock.local(now);
    if(!flipdo::validCivil(current))return 0;
    auto previous=current;
    for(uint32_t offset=session.clock.untilNextMinuteMs(now);offset<=horizon;offset+=60000u) {
        const auto next=session.clock.local(now+offset);
        if(!flipdo::validCivil(next))return offset;
        if(next.year!=current.year || next.month!=current.month || next.day!=current.day)return offset;
        bool candidate=(next.hour*60+next.minute)!=(previous.hour*60+previous.minute+1);
        for(const auto& t:session.engine.state.tasks)if(t.enabled && t.startMinute==next.hour*60+next.minute)candidate=true;
        if(candidate) {
            auto engine=session.engine;
            if(engine.update(next))return offset;
            for(size_t i=0;i<flipdo::TaskCount;++i)
                if(engine.status(i,current)!=engine.status(i,next) || engine.nextDay(i,current)!=engine.nextDay(i,next))return offset;
        }
        previous=next;
        if(horizon-offset<60000u)break;
    }
    return horizon;
}
// Wake before a predicted transition to give NTP time to correct a drifting clock.
// A fresh sync or a failure backoff past the event leaves the normal deadline intact.
constexpr uint32_t preflightWakeMs(uint32_t event,uint32_t horizon,uint32_t opportunity) {
    if(event>=horizon || opportunity>event)return event;
    return std::max(opportunity,event>ntpPreflightLeadMs?event-ntpPreflightLeadMs:0u);
}
inline uint32_t productSleepDuration(const SleepGate& g,uint32_t battery,uint32_t network,uint32_t schedule) {
    if(!g.enabled || g.usb || g.portal || g.dirty || !g.buttonsIdle || !g.displayIdle || !g.radioIdle || !g.serialIdle || g.idleMs<sleepIdleMs)return 0;
    const auto duration=std::min({productMaxSleepMs,battery,network,schedule});
    return duration>=sleepMinMs?duration:0;
}
}
