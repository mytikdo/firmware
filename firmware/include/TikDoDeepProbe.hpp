#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
namespace tikdo {
// Product EXT1 wake mapping. One-based key numbers match physical task order; 7 = Setup.
constexpr std::array<int,7> deepProbePins{{18,17,16,15,14,8,12}};
constexpr uint64_t deepProbeMask() {
    uint64_t mask=0;
    for(int pin:deepProbePins) mask|=uint64_t(1)<<pin;
    return mask;
}
constexpr unsigned deepProbeCode(uint64_t mask, bool timer) {
    if(timer) return 8;
    for(std::size_t i=0;i<deepProbePins.size();++i)
        if(mask==(uint64_t(1)<<deepProbePins[i])) return unsigned(i+1);
    return 9; // ambiguous, zero or unknown mask; never fabricate a task event
}
}
