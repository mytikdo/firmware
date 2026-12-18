#include "TikDoWakeStub.hpp"
#include <esp_attr.h>
#include <esp_sleep.h>
#include <esp_cpu.h>
#include <esp_rom_sys.h>
#include <soc/soc.h>
#include <soc/rtc_cntl_reg.h>
#include <soc/timer_group_reg.h>
#include <soc/rtc_io_reg.h>
#include <soc/sens_reg.h>
#include <soc/rtc.h>

namespace {
// RTC fast memory only: no Arduino, flash data, logging, allocation or NVS.
RTC_FAST_ATTR volatile uint32_t ran=0, cause=0, raw=0, live=0, key=0, duration=0, result=0, cpuMHz=0, feedRounds=0;
static inline __attribute__((always_inline)) uint32_t lowInputs() {
    return (~(REG_READ(RTC_GPIO_IN_REG)>>RTC_GPIO_IN_NEXT_S)) & uint32_t(tikdo::deepProbeMask());
}
// Only service the boot watchdogs during the bounded observation loop. Do not
// change watchdog configuration, enable bits or timeout stages. Restore write
// protection as found. No flash calls are legal in this early execution phase.
static inline __attribute__((always_inline)) void feedBootWatchdogs() {
    constexpr uint32_t unlock=0x50d83aa1u;
    if(REG_READ(RTC_CNTL_WDTCONFIG0_REG)&(RTC_CNTL_WDT_EN|RTC_CNTL_WDT_FLASHBOOT_MOD_EN)) {
        const uint32_t protection=REG_READ(RTC_CNTL_WDTWPROTECT_REG);
        REG_WRITE(RTC_CNTL_WDTWPROTECT_REG,unlock);
        REG_WRITE(RTC_CNTL_WDTFEED_REG,RTC_CNTL_WDT_FEED);
        REG_WRITE(RTC_CNTL_WDTWPROTECT_REG,protection);
    }
    if(REG_READ(TIMG_WDTCONFIG0_REG(0))&(TIMG_WDT_EN|TIMG_WDT_FLASHBOOT_MOD_EN)) {
        const uint32_t protection=REG_READ(TIMG_WDTWPROTECT_REG(0));
        REG_WRITE(TIMG_WDTWPROTECT_REG(0),unlock);
        REG_WRITE(TIMG_WDTFEED_REG(0),1u);
        REG_WRITE(TIMG_WDTWPROTECT_REG(0),protection);
    }
    ++feedRounds;
}
static void RTC_IRAM_ATTR productWakeStub() {
    // Snapshot the EXT1 status before normal boot can change RTC registers.
    cause=REG_GET_FIELD(RTC_CNTL_SLP_WAKEUP_CAUSE_REG,RTC_CNTL_WAKEUP_CAUSE);
    raw=REG_GET_FIELD(RTC_CNTL_EXT_WAKEUP1_STATUS_REG,RTC_CNTL_EXT_WAKEUP1_STATUS);
    ran=1;
    if(cause & RTC_EXT1_TRIG_EN) {
        // S3 needs the RTC IO mux clock for reading live RTC input registers.
        REG_SET_BIT(SENS_SAR_PERI_CLK_GATE_CONF_REG,SENS_IOMUX_CLK_EN_M);
        const uint32_t mhz=esp_rom_get_cpu_ticks_per_us();
        cpuMHz=mhz;
        const uint32_t first=lowInputs();
        const uint32_t hardware=raw;
        // Never guess from multiple or unrelated keys. A zero latch may be
        // recovered only from a single live key confirmed by a second read.
        if(hardware==0 && mhz>=10 && mhz<=240) {
            esp_rom_delay_us(1000);
            if(first==lowInputs())live=first;
        } else live=first;
        const uint32_t selected=hardware?hardware:uint32_t(live);
        if(selected && !(selected&(selected-1u)) && !(selected&~tikdo::taskWakePins)) {
            key=selected;
            if(first==selected && live==selected && mhz>=10 && mhz<=240) {
                // Observe the press before the bootloader; wait only until
                // a stable release or 2 s proven hold. A hard iteration limit
                // prevents an unbounded wake stub even if the clock is wrong.
                const uint32_t start=esp_cpu_get_cycle_count(), ticksPerMs=mhz*1000u;
                uint32_t releasedAt=UINT32_MAX;
                for(uint32_t i=0;i<2200;++i) {
                    // Feed every 32 samples (about 32 ms), only while the
                    // loop is progressing, and never past its hard limit.
                    if((i&31u)==0)feedBootWatchdogs();
                    const uint32_t elapsed=(esp_cpu_get_cycle_count()-start)/ticksPerMs;
                    if(lowInputs()&selected) {
                        releasedAt=UINT32_MAX;
                        if(elapsed>=2000u) {duration=2000;result=3;break;}
                    } else {
                        if(releasedAt==UINT32_MAX)releasedAt=elapsed;
                        if(elapsed-releasedAt>=80u) {
                            duration=releasedAt;result=releasedAt>=2000u?2u:1u;break;
                        }
                    }
                    if(elapsed>=2085u)break;
                    esp_rom_delay_us(1000);
                }
            }
        }
    }
    esp_default_wake_deep_sleep();
}
}
namespace tikdo {
void armProductWakeStub(bool product) {
    ran=cause=raw=live=key=duration=result=cpuMHz=feedRounds=0;
    esp_set_deep_sleep_wake_stub(product?productWakeStub:esp_default_wake_deep_sleep);
}
EarlyWake consumeProductWakeStub() {
    EarlyWake w{ran,cause,raw,live,key,duration,result,cpuMHz,feedRounds};
    armProductWakeStub(false);
    return w;
}
}
