#pragma once

#include <cstdint>
#include <type_traits>
#include "../AudioSettings.h"
#include "../DelayedPin.h"

enum class Mirroring {
    HORIZONTAL,
    VERTICAL,
    ONESCREEN_LO,
    ONESCREEN_HI,
    FOURSCREEN,
};

namespace mapper_helpers {

inline uint16_t maskBank(uint16_t bank, uint16_t numBanks) {
    if (numBanks == 0)
        return 0;
    if ((numBanks & (numBanks - 1)) == 0)
        return bank & (numBanks - 1);
    return bank % numBanks;
}

inline uint32_t mapPrg16k_fixedHi(uint16_t addr, uint16_t bankLo,
                                  uint16_t prgBanks) {
    if (addr < 0xC000)
        return (uint32_t)maskBank(bankLo, prgBanks) * 0x4000 + (addr & 0x3FFF);
    return (uint32_t)maskBank(prgBanks - 1, prgBanks) * 0x4000 +
           (addr & 0x3FFF);
}

inline uint32_t mapPrg16k_fixedLo(uint16_t addr, uint16_t bankHi,
                                  uint16_t prgBanks) {
    if (addr < 0xC000)
        return (uint32_t)0 * 0x4000 + (addr & 0x3FFF);
    return (uint32_t)maskBank(bankHi, prgBanks) * 0x4000 + (addr & 0x3FFF);
}

inline uint32_t mapPrg32k(uint16_t addr, uint16_t bank32, uint16_t prgBanks) {
    uint16_t n = prgBanks / 2;
    if (n == 0)
        n = 1;
    return (uint32_t)maskBank(bank32, n) * 0x8000 + (addr & 0x7FFF);
}

inline uint32_t mapChr8k(uint16_t addr, uint16_t bank, uint16_t chrBanks) {
    if (chrBanks == 0)
        return addr & 0x1FFF;
    return (uint32_t)maskBank(bank, chrBanks) * 0x2000 + (addr & 0x1FFF);
}

inline bool chrRamWrite(uint16_t addr, uint32_t &mapped, uint16_t chrBanks) {
    if (addr <= 0x1FFF && chrBanks == 0) {
        mapped = addr;
        return true;
    }
    return false;
}

} // namespace mapper_helpers

struct CartMemory {
    uint8_t* prg;
    size_t prgSize;
    uint8_t* chr;
    size_t chrSize;
    uint8_t* prgRam;
};

class Mapper {
public:
    Mapper(uint16_t prgBanks, uint16_t chrBanks)
        : prgBanks(prgBanks), chrBanks(chrBanks) {}
    virtual ~Mapper() = default;

    virtual bool cpuMapRead(uint16_t addr, uint32_t &mapped, uint8_t &data) = 0;
    virtual void cpuMapWrite(uint16_t addr, uint32_t &mapped, uint8_t data) = 0;
    virtual bool ppuMapRead(uint16_t addr, uint32_t &mapped) = 0;
    virtual bool ppuMapWrite(uint16_t addr, uint32_t &mapped) = 0;
    virtual bool cpuReadDirect(uint16_t, uint8_t &) { return false; }
    virtual bool cpuWriteDirect(uint16_t, uint8_t) { return false; }
    virtual bool ppuReadDirect(uint16_t, uint8_t &) { return false; }
    virtual bool ppuWriteDirect(uint16_t, uint8_t) { return false; }

    virtual void reset() {}

    virtual Mirroring mirror() const { return Mirroring::HORIZONTAL; }
    virtual bool hasDynamicMirror() const { return false; }

    virtual bool irqState() const { return false; }
    virtual void irqClear() {}

    virtual void ppuAddress(uint16_t /*addr*/) {}
    virtual void ppuReadCycle(uint16_t /*addr*/) {}
    virtual void clockPpu() { a12LowQualified.tick(); }
    virtual bool observesPpuBus() const { return false; }

    virtual void clock() {}

    virtual float audioOutput() const { return 0.0f; }

    virtual bool hasBusConflicts() const { return false; }
    virtual bool hasPrgRam() const { return true; }

    virtual void setAudioSettings(AudioSettings& settings) {}

    void setChrRam1kBanks(uint16_t banks) { chrRam1kBanks = banks; }

    virtual const char* name() const = 0;

    virtual std::unique_ptr<Mapper> clone() const = 0;

    virtual uint8_t readCpu(const CartMemory& m, uint16_t addr, uint8_t openBus) {
        return readCpu(*this, m, addr, openBus);
    }
    virtual void writeCpu(const CartMemory& m, uint16_t addr, uint8_t data) {
        writeCpu(*this, m, addr, data);
    }
    virtual bool readPpu(const CartMemory& m, uint16_t addr, uint8_t& data) {
        return readPpu(*this, m, addr, data);
    }
    virtual bool writePpu(const CartMemory& m, uint16_t addr, uint8_t data) {
        return writePpu(*this, m, addr, data);
    }
    virtual Mirroring currentMirroring(Mirroring hardwired) const {
        return currentMirroring(*this, hardwired);
    }

protected:
    template <class M>
    static uint8_t readCpu(M& self, const CartMemory& m, uint16_t addr, uint8_t openBus) {
        uint8_t data = openBus;
        if (self.cpuReadDirect(addr, data)) return data;
        if (self.hasPrgRam() && addr >= 0x6000 && addr <= 0x7FFF) return m.prgRam[addr & 0x1FFF];
        uint32_t mapped = 0;
        if (self.cpuMapRead(addr, mapped, data)) return mapped < m.prgSize ? m.prg[mapped] : data;
        return openBus;
    }

    template <class M>
    static void writeCpu(M& self, const CartMemory& m, uint16_t addr, uint8_t data) {
        if (self.cpuWriteDirect(addr, data)) return;
        if (self.hasPrgRam() && addr >= 0x6000 && addr <= 0x7FFF) {
            m.prgRam[addr & 0x1FFF] = data;
            return;
        }
        if (self.hasBusConflicts() && addr >= 0x8000) {
            uint32_t romOff = 0;
            uint8_t dummy = 0;
            if (self.cpuMapRead(addr, romOff, dummy) && romOff < m.prgSize)
                data &= m.prg[romOff];
        }
        uint32_t mapped = 0;
        self.cpuMapWrite(addr, mapped, data);
    }

    template <class M>
    static bool readPpu(M& self, const CartMemory& m, uint16_t addr, uint8_t& data) {
        self.ppuReadCycle(addr);
        if (self.ppuReadDirect(addr, data)) return true;
        uint32_t mapped = 0;
        if (!self.ppuMapRead(addr, mapped)) return false;
        if (mapped < m.chrSize) data = m.chr[mapped];
        return true;
    }

    template <class M>
    static bool writePpu(M& self, const CartMemory& m, uint16_t addr, uint8_t data) {
        if (self.ppuWriteDirect(addr, data)) return true;
        uint32_t mapped = 0;
        if (!self.ppuMapWrite(addr, mapped)) return false;
        if (mapped < m.chrSize) m.chr[mapped] = data;
        return true;
    }

    template <class M>
    static Mirroring currentMirroring(const M& self, Mirroring hardwired) {
        return self.hasDynamicMirror() ? self.mirror() : hardwired;
    }

    bool a12RisingEdge(uint16_t addr) {
        const bool a12High = (addr & 0x1000) != 0;
        if (a12High == a12) return false;
        a12 = a12High;
        if (!a12) {
            a12LowQualified.set(true, 12);
            return false;
        }
        const bool edge = a12LowQualified.get();
        a12LowQualified.force(false);
        return edge;
    }

    void resetA12() {
        a12 = false;
        a12LowQualified.force(false);
        a12LowQualified.set(true, 12);
    }

    uint16_t prgBanks;
    uint16_t chrBanks;
    uint16_t chrRam1kBanks = 8;

private:
    bool a12 = false;
    DelayedPin<bool> a12LowQualified{false};
};

template <class T>
class MapperDispatch final : public T {
public:
    using T::T;

    uint8_t readCpu(const CartMemory& m, uint16_t addr, uint8_t openBus) override {
        return Mapper::readCpu(*this, m, addr, openBus);
    }
    void writeCpu(const CartMemory& m, uint16_t addr, uint8_t data) override {
        Mapper::writeCpu(*this, m, addr, data);
    }
    bool readPpu(const CartMemory& m, uint16_t addr, uint8_t& data) override {
        return Mapper::readPpu(*this, m, addr, data);
    }
    bool writePpu(const CartMemory& m, uint16_t addr, uint8_t data) override {
        return Mapper::writePpu(*this, m, addr, data);
    }
    Mirroring currentMirroring(Mirroring hardwired) const override {
        return Mapper::currentMirroring(*this, hardwired);
    }
    bool observesPpuBus() const override {
        return !std::is_same_v<decltype(&T::ppuAddress), decltype(&Mapper::ppuAddress)>
            || !std::is_same_v<decltype(&T::clockPpu), decltype(&Mapper::clockPpu)>;
    }
    std::unique_ptr<Mapper> clone() const override {
        return std::make_unique<MapperDispatch>(*this);
    }
};
