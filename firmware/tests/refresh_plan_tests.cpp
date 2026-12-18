#include "TikDoRefreshPlan.hpp"
#include <cassert>
#include <iostream>
using namespace tikdo;
int main() {
    static_assert(layoutLeft==12 && layoutRight==444 && layoutCenter==228);
    static_assert(refreshBoxX==408 && refreshBoxX+refreshBoxSize==layoutRight);
    static_assert(footerCenterY>refreshBottom+20 && footerCenterY<780);
    unsigned sample=0;
    auto first=makeSetupKey([&]{return sample++;});
    auto second=makeSetupKey([&]{return sample++;});
    assert(std::string(first.data())=="ABCDEFGHJKLM" && first.back()==0 && first!=second);
    DisplayView setupSession;
    setupSession.setup=true;
    setupSession.setupKey=first;
    auto next=setupSession;
    next.setupKey=second;
    assert(next!=setupSession && changedRegion(setupSession,next).h==72);
    assert(changedRegion(setupSession,DisplayView{}).h==72);
    DisplayView a;
    for(auto& row:a.rows) {row.name="Aufgabe";row.status=flipdo::Status::Open;}
    auto b=a;
    assert(changedRegion(a,b).empty());
    b.rows[0].status=flipdo::Status::Done;
    auto r=changedRegion(a,b);
    assert(r.x==408 && r.w==36 && r.y==40 && r.h==40);
    b.rows[0].nextStart="Morgen";
    r=changedRegion(a,b);assert(r.x==0 && r.w==480 && r.y==0 && r.h==128);
    b=a;b.rows[0].status=flipdo::Status::Done;b.rows[5].status=flipdo::Status::Done;
    r=changedRegion(a,b);assert(r.x==408 && r.w==36 && r.y==40 && r.y+r.h>=685);
    constexpr int expectedCenters[]={62,183,304,425,546,667};
    for(size_t i=0;i<6;++i) {
        assert(taskRowMid(i)==expectedCenters[i]);
        b=a;b.rows[i].status=flipdo::Status::Done;
        r=changedRegion(a,b);
        assert(r.x==408 && r.w==36 && r.y<=taskRowMid(i)-18 && r.y+r.h>=taskRowMid(i)+18);
        assert(r.y>=taskRowTop(i) && r.y+r.h<=taskRowTop(i+1));
        b=a;b.rows[i].name="Changed task";
        r=changedRegion(a,b);
        assert(r.x==0 && r.w==480 && r.y<=taskRowTop(i) && r.y+r.h>taskRowTop(i+1));
        assert(r.y+r.h<=736);
    }
    b=a;b.rows[3].name="Neuer Name";r=changedRegion(a,b);assert(r.x==0 && r.w==480);
    b=a;b.footer="Heute";r=changedRegion(a,b);assert(r.y==728 && r.y+r.h==800);
    b=a;b.setup=true;r=changedRegion(a,b);assert(r.y==728 && r.h==72);
    b=a;b.batteryPercent=62;r=changedRegion(a,b);
    assert(r.x==0 && r.w==refreshBatteryRight && r.y==728 && r.h==72);
    assert(changedRegion(b,b).empty());
    auto charging=b;charging.chargeTrend=true;
    r=changedRegion(b,charging);assert(r.x==0&&r.w==refreshBatteryRight&&r.y==728&&r.h==72);
    auto reserve=makeChargeView(true);r=changedRegion(b,reserve);
    assert(r.x==0&&r.y==0&&r.w==480&&r.h==800);
    assert(changedRegion(reserve,reserve).empty());
    assert(reserve!=makeChargeView(false));assert(reserve!=makeChargeView(true,true));
    auto noBattery=b;noBattery.batteryPercent=batteryUnknown;
    r=changedRegion(b,noBattery);assert(r.w==refreshBatteryRight && r.y==728);
    b.rows[0].status=flipdo::Status::Done;
    r=changedRegion(a,b);assert(r.x==0 && r.w==444 && r.y==40 && r.y+r.h==800);
    assert(!cleanupDue(4,0,100000));assert(!cleanupDue(5,1000,3999));assert(cleanupDue(5,1000,4000));
    assert(cleanupDue(5,UINT32_MAX-100,3000));
    RefreshMailbox m;DisplayView out;bool force=false;
    assert(!m.take(out,force));m.force();assert(!m.take(out,force));
    assert(m.publish(a));assert(m.take(out,force)&&force&&out==a);
    assert(!m.publish(a));assert(!m.take(out,force));
    b=a;b.rows[0].status=flipdo::Status::Done;assert(m.publish(b));
    auto c=b;c.rows[1].status=flipdo::Status::Done;assert(m.publish(c));
    // While an earlier frame is being drawn, later snapshots replace one another.
    assert(m.take(out,force)&&!force&&out==c);
    m.force();assert(m.publish(a));assert(m.take(out,force)&&force&&out==a);
    assert(!m.take(out,force));
    // Clock changes force the newest snapshot even if all visible fields match.
    assert(m.publish(a,true));assert(m.take(out,force)&&force&&out==a);
    assert(m.publish(b,true));assert(m.publish(c));
    assert(m.take(out,force)&&force&&out==c);assert(!m.take(out,force));
    flipdo::Session session;
    assert(session.clock.adjustmentRevision()==0);
    session.command("time invalid",0);assert(session.clock.adjustmentRevision()==0);
    session.command("time 2026-12-08T14:00:00Z",0);
    assert(session.clock.adjustmentRevision()==1);
    session.command("status",10);assert(session.clock.adjustmentRevision()==1);
    session.command("time 2026-12-08T14:00:00Z",20);
    assert(session.clock.adjustmentRevision()==2);
    session.clock.set(1796740000,30,true);assert(session.clock.adjustmentRevision()==2);
    session.clock.invalidate();assert(session.clock.adjustmentRevision()==3);
    session.clock.set(1796740000,40,true);assert(session.clock.adjustmentRevision()==4);
    std::cout<<"Refresh plan checks passed\n";
}
