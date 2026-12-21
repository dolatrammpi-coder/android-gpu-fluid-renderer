#pragma once
#include "SurfaceWaveGrid.h"

namespace scenephysics {
// All bodies read the completed water field from the previous tick. Only after
// every body is integrated are new impulses injected and the water advanced.
// This explicit ordering is independent of model order and video frame rate.
class CoupledWaterClock {
    int completed=0;
    bool initialized=false;
public:
    void reset() {completed=0;initialized=false;}
    template<class Step>
    bool advance(float seconds,Step step) {
        const int target=SurfaceWaveGrid::ticks(std::max(0.f,seconds));
        if(!initialized) {
            if(!step(0.f,0.f))return false;
            initialized=true;
        }
        while(completed<target) {
            const float previous=completed/120.f;
            if(!step((completed+1)/120.f,previous))return false;
            ++completed;
        }
        return true;
    }
};
} // namespace scenephysics
