// What carries the link's datagrams: the local network (lan.cpp) or the room service's connections (online.cpp). An address is a
// number; each datagram arrives whole or not at all.
//
// Copyright (C) 2026 the nsmb-ds-recomp authors. GPL-3.0-or-later.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace link
{
class Carrier
{
public:
    using Take = std::function<void(uint64_t from, const uint8_t* data, size_t size)>;
    virtual ~Carrier() = default;
    virtual bool Open(bool host) = 0;
    virtual void Send(uint64_t to, const std::vector<uint8_t>& data) = 0;
    virtual void SendAll(const std::vector<uint8_t>& data) = 0;         // to every host there may be
    virtual void Wait(int ms, const Take& take) = 0;                    // for so long at most, and what has come
    virtual void Players(int count, bool open) { (void)count, (void)open; }     // of this host's game
};
std::unique_ptr<Carrier> MakeLan(bool loopback, int port);          // port: 0: the usual one
}
