#pragma once
#include "MouseInput.h"
#include "serial/serial.h"
#include <chrono>
#include <iostream>
#include <mutex>
#include <thread>
#include <string_view>
#include <algorithm>

namespace ferrum {
inline bool validPort(std::string_view port)
{
    return port.size() >= 4 && port.size() <= 8 && port.substr(0, 3) == "COM" &&
        port[3] != '0' && port.find_first_not_of("0123456789", 3) == std::string_view::npos;
}

inline bool versionReply(std::string_view line, bool legacy)
{
    if (legacy) return line == "kmbox: 2.0.0 Aug 31 2020 21:49:51";
    if (line.empty() || line.front() != 'v') return false;
    line.remove_prefix(1);
    for (int i = 0; i < 3; ++i) {
        auto end = line.find_first_not_of("0123456789");
        if (line.empty() || end == 0) return false;
        if (i == 2) return end == std::string_view::npos;
        if (end == std::string_view::npos || line[end] != '.') return false;
        line.remove_prefix(end + 1);
    }
    return false;
}

template<class Port = serial::Serial>
class SerialInput final : public IMouseInput {
    Port port_;
    const bool legacy_;
    mutable std::mutex mutex_;
    bool ready_ = false;
    bool pressed_ = false;

    bool writeLine(const std::string& line)
    {
        auto packet = line + "\r\n";
        return port_.write(packet) == packet.size();
    }
    bool identify()
    {
        port_.flushInput();
        if (!writeLine(legacy_ ? "km.version()" : "ferrum.version()")) return false;
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
        std::string buffer;
        while (std::chrono::steady_clock::now() < end && buffer.size() < 1024) {
            auto available = port_.available();
            if (!available) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }
            buffer += port_.read((std::min)(available, size_t(256)));
            size_t split;
            while ((split = buffer.find_first_of("\r\n")) != std::string::npos) {
                if (versionReply(buffer.substr(0, split), legacy_)) return true;
                buffer.erase(0, split + 1);
            }
        }
        return false;
    }
    bool send(const std::string& line, int button = -1)
    {
        std::lock_guard<std::mutex> guard(mutex_);
        if (!ready_) return false;
        try {
            const size_t pending = port_.available();
            if (pending) port_.read((std::min)(pending, size_t(1024)));
            if (writeLine(line)) {
                if (button >= 0) pressed_ = button != 0;
                return true;
            }
        } catch (const std::exception& ex) {
            std::cerr << "[Ferrum] " << ex.what() << std::endl;
        }
        ready_ = false;
        return false;
    }
public:
    SerialInput(const std::string& port, bool legacy, int baud) : legacy_(legacy)
    {
        if (!validPort(port) || baud < 9600 || baud > 3000000) return;
        try {
            port_.setPort(port);
            port_.setBaudrate(static_cast<unsigned long>(baud));
            auto timeout = serial::Timeout::simpleTimeout(50);
            port_.setTimeout(timeout);
            port_.open();
            ready_ = identify();
            if (!ready_) {
                std::cerr << "[Ferrum] Unexpected version or timeout on " << port << std::endl;
                port_.close();
            }
        } catch (const std::exception& ex) {
            std::cerr << "[Ferrum] " << ex.what() << std::endl;
        }
    }
    ~SerialInput() override
    {
        try { if (pressed_ && port_.isOpen()) writeLine("km.left(0)"); }
        catch (...) {}
    }
    const char* name() const override { return legacy_ ? "FERRUM_LEGACY" : "FERRUM_SERIAL"; }
    bool isOpen() const override { std::lock_guard<std::mutex> guard(mutex_); return ready_; }
    bool move(int x, int y) override {
        return send("km.move(" + std::to_string(x) + "," + std::to_string(y) + ")");
    }
    bool leftDown() override { return send("km.left(1)", 1); }
    bool leftUp() override { return send("km.left(0)", 0); }
};
}
