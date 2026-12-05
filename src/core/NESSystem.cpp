#include "NESSystem.h"

void NESSystem::clockOneCycle() {
    ppu.clock();
    ppu.clock();
    cart.clock();
    a2a03.clockPhi1();
    a2a03.clockPhi2Write();
    ppu.clock();
    if (system == NESStandard::PAL && a2a03.getCPU().getCycle() % 5 == 0)
        ppu.clock();
    a2a03.clockPhi2();

    pushAudioOutput(cart.audioOutput());
}
