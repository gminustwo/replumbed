// A load or store of arm64 code, done by hand: arm64 has no way for a program to run one instruction alone, so what faults at video
// memory (game_host.cpp) is not run but done here.
#pragma once
#include <cstdint>
#include <cstring>

namespace arm64
{
struct Registers
{
    uint64_t x[31], sp, pc;
    uint8_t v[32][16];
    bool vChanged;
};

// read and write get the address and up to 16 bytes. false: an instruction that isn't known here, and nothing has happened.
template <class Read, class Write>
bool Access(Registers& r, uint32_t code, Read read, Write write)
{
    const unsigned rt = code & 31, rn = code >> 5 & 31, rt2 = code >> 10 & 31;
    const bool vector = code >> 26 & 1;
    uint64_t base = rn == 31 ? r.sp : r.x[rn];
    int64_t offset = 0;
    bool load = false, before = true, back = false;       // (the offset counts before the access; it stays in the register)
    unsigned size = 0, count = 1, sign = 0;                             // bytes of one register; sign: to how many bytes it is extended

    if ((code & 0x3A000000) == 0x28000000)                              // two registers
    {
        const unsigned opc = code >> 30, mode = code >> 23 & 3;
        if (opc == 3 || (opc == 1 && !vector && !(code >> 22 & 1))) return false;
        load = code >> 22 & 1;
        size = vector ? 4u << opc : opc == 2 ? 8 : 4;
        sign = !vector && opc == 1 ? 8 : 0;
        count = 2;
        offset = (int64_t)((int32_t)(code << 10) >> 25) * size;
        before = mode != 1;
        back = mode & 1;
    }
    else if ((code & 0x3A000000) == 0x38000000)                         // one register
    {
        const unsigned opc = code >> 22 & 3, power = code >> 30;
        if (vector)
        {
            if (opc >= 2 && power) return false;
            size = opc >= 2 ? 16 : 1u << power;
            load = opc & 1;
        }
        else
        {
            if (opc >= 2 && (power == 3 || (power == 2 && opc == 3))) return false;
            size = 1u << power;
            load = opc != 0;
            sign = opc == 2 ? 8 : opc == 3 ? 4 : 0;
        }
        if (code >> 24 & 1) offset = (int64_t)(code >> 10 & 0xFFF) * size;
        else if (!(code >> 21 & 1))
        {
            const unsigned mode = code >> 10 & 3;
            offset = (int32_t)(code << 11) >> 23;
            before = mode != 1;
            back = mode & 1;
        }
        else
        {
            if ((code >> 10 & 3) != 2) return false;
            const unsigned rm = code >> 16 & 31, option = code >> 13 & 7;
            const uint64_t m = rm == 31 ? 0 : r.x[rm];
            if (option == 2) offset = (uint32_t)m;
            else if (option == 6) offset = (int32_t)m;
            else if (option == 3 || option == 7) offset = (int64_t)m;
            else return false;
            if (code >> 12 & 1) offset *= size;
        }
    }
    else return false;

    const uint64_t at = before ? base + offset : base;
    for (unsigned i = 0; i < count; i++)
    {
        const unsigned reg = i ? rt2 : rt;
        uint8_t bytes[16] = {};
        if (!load)
        {
            if (vector) memcpy(bytes, r.v[reg], size);
            else if (reg != 31) memcpy(bytes, &r.x[reg], size);
            write(at + i * size, bytes, size);
            continue;
        }
        read(at + i * size, bytes, size);
        if (vector) { memcpy(r.v[reg], bytes, 16); r.vChanged = true; continue; }
        uint64_t value;
        memcpy(&value, bytes, 8);
        if (sign)
        {
            const unsigned shift = 64 - size * 8;
            value = (uint64_t)((int64_t)(value << shift) >> shift);
            if (sign == 4) value = (uint32_t)value;
        }
        if (reg != 31) r.x[reg] = value;
    }
    if (back) (rn == 31 ? r.sp : r.x[rn]) = base + offset;
    r.pc += 4;
    return true;
}
}
