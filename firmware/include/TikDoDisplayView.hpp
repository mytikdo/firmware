#pragma once
#include <FlipDoCore.hpp>
#include "TikDoBattery.hpp"
#include "TikDoSetupKey.hpp"
#include <array>
#include <cstdio>
#include <string>

namespace tikdo {
// Presentation only. Never creates or alters an Engine cycle or NVS state.
struct DisplayRow {
    std::string name;
    flipdo::Status status = flipdo::Status::Empty;
    std::string nextStart;
    bool operator==(const DisplayRow& b) const {
        return name==b.name && status==b.status && nextStart==b.nextStart;
    }
};
struct DisplayView {
    std::array<DisplayRow,flipdo::TaskCount> rows{};
    std::string footer;
    bool footerIsDate=false;
    int batteryPercent=batteryUnknown;
    bool chargeTrend=false, batteryWarning=false, chargeScreen=false, chargeStorageOk=true, chargeSkipRefresh=false;
    SetupKey setupKey{};
    bool setup=false;
    bool training=false;
    bool operator==(const DisplayView& b) const {
        return rows==b.rows && footer==b.footer && footerIsDate==b.footerIsDate && batteryPercent==b.batteryPercent && chargeTrend==b.chargeTrend && batteryWarning==b.batteryWarning && chargeScreen==b.chargeScreen && chargeStorageOk==b.chargeStorageOk && chargeSkipRefresh==b.chargeSkipRefresh && setupKey==b.setupKey && setup==b.setup && training==b.training;
    }
    bool operator!=(const DisplayView& b) const {return !(*this==b);}
};
inline std::string germanDate(const flipdo::CivilTime& now) {
    if(!flipdo::validCivil(now)) return {};
    static constexpr const char* weekdays[]={"Mo","Di","Mi","Do","Fr","Sa","So"};
    char label[24];
    std::snprintf(label,sizeof(label),"%s, %02d.%02d.",weekdays[flipdo::weekday(flipdo::dayNumber(now.year,now.month,now.day))],now.day,now.month);
    return label;
}
inline DisplayView makeDisplayView(const flipdo::Engine& engine, const flipdo::CivilTime& now,
                                   bool storageReady, bool dirty, bool setup, bool training,
                                   int battery=batteryUnknown, BatteryHealth health={}) {
    DisplayView view;
    view.batteryPercent=(battery>=0 && battery<=100)?battery:batteryUnknown;
    view.chargeTrend=health.rising();view.batteryWarning=health.warning();
    view.setup=setup;
    view.training=training;
    bool clockIssue=!flipdo::validCivil(now);
    for(size_t i=0;i<view.rows.size();++i) {
        auto& row=view.rows[i];
        const auto& task=engine.state.tasks[i];
        row.status=engine.status(i,now);
        if(row.status==flipdo::Status::Empty) continue;
        row.name=task.name;
        if(row.status==flipdo::Status::ClockUnknown) {clockIssue=true; continue;}
        // Only include visible metadata in the refresh comparison.
        const auto next=engine.nextDay(i,now);
        if(next==flipdo::NoCycle) continue;
        const auto today=flipdo::dayNumber(now.year,now.month,now.day);
        const bool nonDaily=task.repeat!=flipdo::Repeat::Daily &&
            !(task.repeat==flipdo::Repeat::Weekdays && task.weekdays==0x7f);
        const bool pending=row.status==flipdo::Status::NotDue;
        const bool doneLater=row.status==flipdo::Status::Done && nonDaily && next>today;
        if(!pending && !doneLater) continue;
        const auto d=flipdo::civilDay(next);
        const auto hour=static_cast<unsigned>(task.startMinute/60);
        const auto minute=static_cast<unsigned>(task.startMinute%60);
        char label[48];
        // These are scheduled start times.
        if(pending && next==today) std::snprintf(label,sizeof(label),"Ab %02u:%02u Uhr",hour,minute);
        else if(pending) std::snprintf(label,sizeof(label),"Ab %02d.%02d. %02u:%02u Uhr",d.day,d.month,hour,minute);
        else std::snprintf(label,sizeof(label),"Nächster Start: %02d.%02d. %02u:%02u",d.day,d.month,hour,minute);
        row.nextStart=label;
    }
    if(!storageReady) view.footer="Speicher prüfen";
    else if(dirty) view.footer="Nicht gespeichert";
    else if(clockIssue) view.footer="Datum/Uhrzeit einstellen";
    else if(view.batteryWarning) view.footer="Akku laden";
    else if(!engine.configured()) view.footer="Aufgaben einrichten";
    else {view.footer=germanDate(now); view.footerIsDate=true;}
    return view;
}
inline DisplayView makeChargeView(bool storageOk,bool skipRefresh=false) {
    DisplayView v;v.chargeScreen=true;v.chargeStorageOk=storageOk;v.chargeSkipRefresh=skipRefresh;return v;
}
} // namespace tikdo
