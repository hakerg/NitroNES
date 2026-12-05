#pragma once
#include <cstdint>
#include <string>
#include <format>
#include "DelayedPin.h"
#include "Tracer.h"

class DMA {
public:
    void reset() { *this = DMA(); }

    template <class Bus>
    void clockPhi1(Bus& bus, bool isPutCycle) {
        action = Action::None;
        const bool cpuRead = bus.pollIsRead();
        const bool getCycle = !isPutCycle;

        if (bus.dmcHasBytesRemaining()) {
            hadBytesRecently.force(true);
        } else if (hadBytesRecently.getTarget()) {
            hadBytesRecently.set(false, 4);
        }
        hadBytesRecently.tick();

        if (dmcPhase == DMCPhase::Idle) {
            if (hadBytesRecently.get() && bus.dmcReadyForFetch()) {
                dmcPhase = DMCPhase::Halt;
                dmcHaltOnPut = bus.dmcDMAHaltOnPut();
                dmcHaltArmed = false;
                dmcAbortPending = true;
            }
        } else if (dmcAbortPending) {
            dmcAbortPending = false;
            if (!hadBytesRecently.getTap(1)) {
                dmcPhase = DMCPhase::Idle;
            }
        }

        switch (dmcPhase) {
            case DMCPhase::Idle:
                break;
            case DMCPhase::Halt:
                if (!dmcHaltArmed && (isPutCycle == dmcHaltOnPut))
                    dmcHaltArmed = true;
                if (dmcHaltArmed && cpuRead)
                    dmcPhase = DMCPhase::Dummy;
                break;
            case DMCPhase::Dummy:
                dmcPhase = DMCPhase::Read;
                break;
            case DMCPhase::Read:
                if (getCycle)
                    action = Action::DMCGet;
                break;
        }

        switch (oamPhase) {
            case OAMPhase::Idle:
                break;
            case OAMPhase::Halt:
                if (cpuRead) { oamPhase = OAMPhase::Transfer; oamHasByte = false; }
                break;
            case OAMPhase::Transfer:
                if (action == Action::None) {
                    if (!oamHasByte) {
                        if (getCycle) action = Action::OAMGet;
                    } else if (isPutCycle) {
                        action = Action::OAMPut;
                    }
                }
                break;
        }

        const bool halted = (oamPhase == OAMPhase::Transfer)
                         || (dmcPhase == DMCPhase::Dummy)
                         || (dmcPhase == DMCPhase::Read);
        rdy = !halted;
    }

    template <class Bus>
    void clockPhi2(Bus& bus) {
        switch (action) {
            case Action::None:
                break;
            case Action::DMCGet:
                bus.loadDMCSample(bus.dmaReadData());
                dmcPhase = DMCPhase::Idle;
                break;
            case Action::OAMGet:
                oamBuffer = bus.dmaReadData();
                oamHasByte = true;
                break;
            case Action::OAMPut:
                bus.writeOAMData(oamBuffer);
                oamHasByte = false;
                if ((oamAddr & 0xFF) == 0xFF) oamPhase = OAMPhase::Idle;
                else                          oamAddr++;
                break;
        }
        emitTrace(bus);
    }

    template <class Bus>
    uint16_t getAddr(Bus& bus) {
        if (action == Action::DMCGet) return bus.getDMCSampleAddress();
        if (action == Action::OAMGet) return oamAddr;
        if (action == Action::OAMPut) return 0x2004;
        return 0;
    }

    void write4014(uint8_t data) {
        oamAddr  = (uint16_t)data << 8;
        oamPhase = OAMPhase::Halt;
    }

    bool overridesAddr() const { return action != Action::None; }
    bool getRDYOut()     const { return rdy; }

    void setTracer(Tracer* t) { tracer = t; }

private:
    enum class OAMPhase { Idle, Halt, Transfer };
    enum class DMCPhase { Idle, Halt, Dummy, Read };
    enum class Action   { None, OAMGet, OAMPut, DMCGet };

    template <class Bus>
    void emitTrace(Bus& bus) {
        if (tracer && tracer->dma) [[unlikely]] writeTrace(bus);
    }

    template <class Bus>
    [[gnu::cold, gnu::noinline]] void writeTrace(Bus& bus) {
        static const char* dmcPh[] = { "Idle", "Halt", "Dummy", "Read" };
        static const char* oamPh[] = { "Idle", "Halt", "Xfer" };
        static const char* acts[]  = { "None", "OAMGet", "OAMPut", "DMCGet" };
        auto buf = std::format("DMA:{}/{} {} @{:04X} hb={}",
                      oamPh[(int)oamPhase & 3],
                      dmcPh[(int)dmcPhase & 3],
                      acts[(int)action    & 3],
                      (unsigned)getAddr(bus),
                      (int)hadBytesRecently.get());
        if (hadBytesRecently.isPending())
            buf += std::format("->{}({})",
                          (int)hadBytesRecently.getTarget(), hadBytesRecently.getDelay());
        tracer->appendDma(buf);
    }

    Tracer* tracer = nullptr;
    bool rdy = true;

    OAMPhase oamPhase = OAMPhase::Idle;
    uint16_t oamAddr  = 0;
    uint8_t  oamBuffer = 0;
    bool     oamHasByte = false;

    DMCPhase dmcPhase = DMCPhase::Idle;
    bool     dmcHaltOnPut = false;
    bool     dmcHaltArmed = false;
    bool     dmcAbortPending = false;
    DelayedPin<bool> hadBytesRecently{false};

    Action action = Action::None;
};