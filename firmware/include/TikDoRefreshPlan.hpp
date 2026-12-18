#pragma once
#include "TikDoDisplayView.hpp"
#include <algorithm>
namespace tikdo {
// Even an unchanged snapshot must receive a full refresh if explicitly forced;
// when changed and controller state has been lost, never use a differential update.
constexpr bool energyFullRefresh(bool haveLast,bool powered,bool forced,unsigned partials,unsigned limit) {
    return !haveLast || !powered || forced || partials>=limit;
}

struct RefreshRegion {
    int x=0,y=0,w=0,h=0;
    bool empty() const {return w==0 || h==0;}
    void include(int a,int b,int c,int d) {
        if(empty()) {x=a;y=b;w=c;h=d;return;}
        const int right=std::max(x+w,a+c),bottom=std::max(y+h,b+d);
        x=std::min(x,a);y=std::min(y,b);w=right-x;h=bottom-y;
    }
};
// All methods are called under the same external mutex on target hardware.
// Value copies deliberately avoid passing std::string through a raw RTOS queue.
struct RefreshMailbox {
    DisplayView latest;
    bool present=false, changed=false, forced=false;
    bool publish(const DisplayView& view,bool forceRefresh=false) {
        // Force and its new snapshot must be published under the same lock.
        if(forceRefresh) forced=true;
        if(present && latest==view) return forceRefresh;
        latest=view;present=true;changed=true;return true;
    }
    void force() {forced=true;}
    bool take(DisplayView& view,bool& forceRefresh) {
        if(!present || (!changed && !forced)) return false;
        view=latest;forceRefresh=forced;changed=false;forced=false;return true;
    }
};
// P002 R3 assembled front, photo calibration 2026-12-13.
constexpr int layoutShiftX=12; // P002 visible right edge, photo-based
constexpr int layoutLeft=24-layoutShiftX, layoutRight=456-layoutShiftX;
constexpr int layoutCenter=240-layoutShiftX;
constexpr int footerCenterY=762, footerDateLeft=300;
constexpr int refreshTop=2,refreshBottom=728,refreshBoxX=420-layoutShiftX,refreshBoxSize=36;
constexpr int taskRowTop(size_t i) {return refreshTop+int(i)*(refreshBottom-refreshTop)/6;}
constexpr int taskRowMid(size_t i) {return (taskRowTop(i)+taskRowTop(i+1))/2;}
constexpr int refreshBatteryRight=144;
constexpr unsigned maxPartialRefreshes=5;
constexpr uint32_t cleanupIdleMs=3000;
inline RefreshRegion changedRegion(const DisplayView& old,const DisplayView& now) {
    RefreshRegion r;
    if(old.chargeScreen!=now.chargeScreen || (now.chargeScreen && old!=now))return {0,0,480,800};
    if(old.setup!=now.setup || old.training!=now.training || old.setupKey!=now.setupKey) r.include(0,refreshBottom+1,480,800-refreshBottom-1);
    if(old.footer!=now.footer || old.footerIsDate!=now.footerIsDate) r.include(0,refreshBottom+1,480,800-refreshBottom-1);
    if(old.batteryPercent!=now.batteryPercent || old.chargeTrend!=now.chargeTrend || old.batteryWarning!=now.batteryWarning) r.include(0,refreshBottom+1,refreshBatteryRight,800-refreshBottom-1);
    for(size_t i=0;i<now.rows.size();++i) {
        const auto& a=old.rows[i];const auto& b=now.rows[i];
        if(a==b) continue;
        const int t=taskRowTop(i);
        const int end=taskRowTop(i+1);
        const int mid=taskRowMid(i);
        if(a.name==b.name && a.nextStart==b.nextStart && a.status!=flipdo::Status::Empty && b.status!=flipdo::Status::Empty)
            r.include(refreshBoxX,mid-refreshBoxSize/2,refreshBoxSize,refreshBoxSize);
        else r.include(0,t,480,end-t+1);
    }
    if(!r.empty()) {const int end=std::min(800,(r.y+r.h+7)&~7);r.y &= ~7;r.h=end-r.y;}
    return r;
}
inline bool cleanupDue(unsigned partials,uint32_t last,uint32_t now) {
    return partials>=maxPartialRefreshes && uint32_t(now-last)>=cleanupIdleMs;
}
}
