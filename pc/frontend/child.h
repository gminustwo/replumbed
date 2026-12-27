// A program that works for this one beside it, unseen: it ends with this one, and what it writes is read line by line.
//
// Copyright (C) 2026 the Replumbed authors. GPL-3.0-or-later.
#pragma once
#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <vector>

class Child
{
public:
    ~Child() { Stop(); }
    // args: the program, then what it is given. line and end (when it is over; not after Stop) are called on a thread of its own.
    bool Start(const std::vector<std::filesystem::path>& args, std::function<void(std::string)> line, std::function<void()> end, std::string& why);
    void Stop();                    // it and all that it started
    bool Running() const { return running; }
    void Join() { if (reader.joinable()) reader.join(); }

private:
    void Read();

    std::function<void(std::string)> Line;
    std::function<void()> End;
    std::thread reader;
    std::atomic<bool> running{false}, stopped{false};
#ifdef _WIN32
    void *process = nullptr, *job = nullptr, *output = nullptr;
#else
    int process = 0, output = -1;
#endif
};
