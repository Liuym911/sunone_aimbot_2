#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <Windows.h>

#include "MouseInput.h"
#include "NetEndpoint.h"
#include "FerrumSerial.h"
#include "CatBoxNative.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

#include "Arduino.h"
#include "KmboxAConnection.h"
#include "KmboxNetConnection.h"
#include "Makcu.h"
#include "RP2350.h"
#include "Teensy41RawHid.h"
#include "config.h"

namespace
{
bool logicalButtonPressed(
    const std::string& keyName,
    bool shootingActive,
    bool zoomingActive,
    bool aimingActive)
{
    if (keyName == "LeftMouseButton")
        return shootingActive;
    if (keyName == "RightMouseButton")
        return zoomingActive;
    if (keyName == "X2MouseButton")
        return aimingActive;
    return false;
}

class DisabledMouseInput final : public IMouseInput
{
public:
    const char* name() const override { return "OFF"; }
    bool isOpen() const override { return false; }
    bool move(int, int) override { return false; }
    bool leftDown() override { return false; }
    bool leftUp() override { return false; }
};

class ArduinoMouseInput final : public IMouseInput
{
public:
    ArduinoMouseInput(
        const std::string& port,
        unsigned int baudrate,
        bool useButtonState,
        ArduinoProtocol protocol = ArduinoProtocol::Legacy)
        : device_(std::make_unique<Arduino>(port, baudrate, protocol)),
          useButtonState_(useButtonState)
    {
    }

    const char* name() const override { return "ARDUINO"; }
    bool isOpen() const override { return device_ && device_->isOpen(); }
    bool move(int dx, int dy) override
    {
        if (!isOpen())
            return false;
        device_->move(dx, dy);
        return true;
    }
    bool leftDown() override
    {
        if (!isOpen())
            return false;
        device_->press();
        return true;
    }
    bool leftUp() override
    {
        if (!isOpen())
            return false;
        device_->release();
        return true;
    }
    bool hasPhysicalButtonState() const override { return useButtonState_; }
    bool keyPressed(const std::string& keyName) override
    {
        return isOpen() && useButtonState_ &&
            logicalButtonPressed(keyName, shootingActive(), zoomingActive(), aimingActive());
    }
    bool aimingActive() const override { return useButtonState_ && device_ && device_->aiming_active; }
    bool shootingActive() const override { return useButtonState_ && device_ && device_->shooting_active; }
    bool zoomingActive() const override { return useButtonState_ && device_ && device_->zooming_active; }
    Arduino* arduino() override { return device_.get(); }

private:
    std::unique_ptr<Arduino> device_;
    bool useButtonState_ = false;
};

class RP2350MouseInput final : public IMouseInput
{
public:
    RP2350MouseInput(const std::string& port, unsigned int baudrate, bool useButtonState)
        : device_(std::make_unique<RP2350>(port, baudrate)),
          useButtonState_(useButtonState)
    {
    }

    const char* name() const override { return "RP2350"; }
    bool isOpen() const override { return device_ && device_->isOpen(); }
    bool move(int dx, int dy) override
    {
        if (!isOpen())
            return false;
        device_->move(dx, dy);
        return true;
    }
    bool leftDown() override
    {
        if (!isOpen())
            return false;
        device_->press();
        return true;
    }
    bool leftUp() override
    {
        if (!isOpen())
            return false;
        device_->release();
        return true;
    }
    bool hasPhysicalButtonState() const override { return useButtonState_; }
    bool keyPressed(const std::string& keyName) override
    {
        return isOpen() && useButtonState_ &&
            logicalButtonPressed(keyName, shootingActive(), zoomingActive(), aimingActive());
    }
    bool aimingActive() const override { return useButtonState_ && device_ && device_->aiming_active.load(); }
    bool shootingActive() const override { return useButtonState_ && device_ && device_->shooting_active.load(); }
    bool zoomingActive() const override { return useButtonState_ && device_ && device_->zooming_active.load(); }
    RP2350* rp2350() override { return device_.get(); }

private:
    std::unique_ptr<RP2350> device_;
    bool useButtonState_ = false;
};

class Teensy41MouseInput final : public IMouseInput
{
public:
    Teensy41MouseInput(const std::string& port, unsigned int baudrate)
        : device_(std::make_unique<Arduino>(port, baudrate, ArduinoProtocol::Teensy41))
    {
    }

    const char* name() const override { return "TEENSY41"; }
    bool isOpen() const override { return device_ && device_->isOpen(); }
    bool move(int dx, int dy) override
    {
        if (!isOpen())
            return false;
        device_->move(dx, dy);
        return true;
    }
    bool leftDown() override
    {
        if (!isOpen())
            return false;
        device_->press();
        return true;
    }
    bool leftUp() override
    {
        if (!isOpen())
            return false;
        device_->release();
        return true;
    }
    bool hasPhysicalButtonState() const override { return true; }
    bool keyPressed(const std::string& keyName) override
    {
        return isOpen() &&
            logicalButtonPressed(keyName, shootingActive(), zoomingActive(), aimingActive());
    }
    bool aimingActive() const override { return device_ && device_->aiming_active; }
    bool shootingActive() const override { return device_ && device_->shooting_active; }
    bool zoomingActive() const override { return device_ && device_->zooming_active; }
    Arduino* arduino() override { return device_.get(); }

private:
    std::unique_ptr<Arduino> device_;
};

class Teensy41RawHidMouseInput final : public IMouseInput
{
public:
    explicit Teensy41RawHidMouseInput(const Config& config)
        : device_(std::make_unique<Teensy41RawHid>(config))
    {
    }

    const char* name() const override { return "TEENSY41_HID"; }
    bool isOpen() const override { return device_ && device_->isOpen(); }
    bool move(int dx, int dy) override
    {
        if (!isOpen())
            return false;
        return device_->move(dx, dy);
    }
    bool leftDown() override
    {
        if (!isOpen())
            return false;
        return device_->press();
    }
    bool leftUp() override
    {
        if (!isOpen())
            return false;
        return device_->release();
    }
    bool hasPhysicalButtonState() const override { return true; }
    bool keyPressed(const std::string& keyName) override
    {
        return isOpen() &&
            logicalButtonPressed(keyName, shootingActive(), zoomingActive(), aimingActive());
    }
    bool aimingActive() const override { return device_ && device_->aimingActive(); }
    bool shootingActive() const override { return device_ && device_->shootingActive(); }
    bool zoomingActive() const override { return device_ && device_->zoomingActive(); }
    Teensy41RawHid* teensy41RawHid() override { return device_.get(); }

private:
    std::unique_ptr<Teensy41RawHid> device_;
};

class KmboxNetMouseInput final : public IMouseInput
{
public:
    KmboxNetMouseInput(const char* label, const std::string& ip, const std::string& port, const std::string& uuid)
        : label_(label), state_(std::make_shared<State>())
    {
        if (!validNetEndpoint(ip, port, uuid)) return;
        state_->connecting.store(true);
        std::thread([state = state_, ip, port, uuid] {
            auto device = std::make_unique<KmboxNetConnection>(ip, port, uuid);
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                state->device = std::move(device);
            }
            state->connecting.store(false);
            }).detach();
    }

    ~KmboxNetMouseInput() override
    {
        if (!state_)
            return;

        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->device.reset();
        state_->connecting.store(false);
    }

    const char* name() const override { return label_; }
    bool isOpen() const override
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        return state_->device && state_->device->isOpen();
    }
    bool move(int dx, int dy) override
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        if (!state_->device || !state_->device->isOpen())
            return false;
        state_->device->move(dx, dy);
        return true;
    }
    bool leftDown() override
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        if (!state_->device || !state_->device->isOpen())
            return false;
        state_->device->leftDown();
        return true;
    }
    bool leftUp() override
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        if (!state_->device || !state_->device->isOpen())
            return false;
        state_->device->leftUp();
        return true;
    }
    bool hasPhysicalButtonState() const override { return true; }
    bool keyPressed(const std::string& keyName) override
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        KmboxNetConnection* device = state_->device.get();
        if (!device || !device->isOpen())
            return false;

        if (keyName == "LeftMouseButton" && device->monitorMouseLeft() == 1)
            return true;
        if (keyName == "RightMouseButton" && device->monitorMouseRight() == 1)
            return true;
        if (keyName == "MiddleMouseButton" && device->monitorMouseMiddle() == 1)
            return true;
        if (keyName == "X1MouseButton" && device->monitorMouseSide1() == 1)
            return true;
        if (keyName == "X2MouseButton" && device->monitorMouseSide2() == 1)
            return true;

        return logicalButtonPressed(
            keyName,
            device->shooting_active.load(),
            device->zooming_active.load(),
            device->aiming_active.load());
    }
    bool aimingActive() const override
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        return state_->device && state_->device->aiming_active.load();
    }
    bool shootingActive() const override
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        return state_->device && state_->device->shooting_active.load();
    }
    bool zoomingActive() const override
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        return state_->device && state_->device->zooming_active.load();
    }
    KmboxNetConnection* kmboxNet() override
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        return state_->device.get();
    }

private:
    struct State
    {
        mutable std::mutex mutex;
        std::unique_ptr<KmboxNetConnection> device;
        std::atomic<bool> connecting{ false };
    };

    const char* label_;
    std::shared_ptr<State> state_;
};

class KmboxAMouseInput final : public IMouseInput
{
public:
    explicit KmboxAMouseInput(const std::string& pidvid)
        : device_(std::make_unique<KmboxAConnection>(pidvid))
    {
    }

    const char* name() const override { return "KMBOX_A"; }
    bool isOpen() const override { return device_ && device_->isOpen(); }
    bool move(int dx, int dy) override
    {
        if (!isOpen())
            return false;
        device_->move(dx, dy);
        return true;
    }
    bool leftDown() override
    {
        if (!isOpen())
            return false;
        device_->leftDown();
        return true;
    }
    bool leftUp() override
    {
        if (!isOpen())
            return false;
        device_->leftUp();
        return true;
    }
    KmboxAConnection* kmboxA() override { return device_.get(); }

private:
    std::unique_ptr<KmboxAConnection> device_;
};

class MakcuMouseInput final : public IMouseInput
{
public:
    MakcuMouseInput(const std::string& port, unsigned int baudrate, bool useButtonState)
        : device_(std::make_unique<MakcuConnection>(port, baudrate)),
          useButtonState_(useButtonState)
    {
    }

    const char* name() const override { return "MAKCU"; }
    bool isOpen() const override { return device_ && device_->isOpen(); }
    bool move(int dx, int dy) override
    {
        if (!isOpen())
            return false;
        device_->move(dx, dy);
        return true;
    }
    bool leftDown() override
    {
        if (!isOpen())
            return false;
        device_->press(0);
        return true;
    }
    bool leftUp() override
    {
        if (!isOpen())
            return false;
        device_->release(0);
        return true;
    }
    bool hasPhysicalButtonState() const override { return useButtonState_; }
    bool keyPressed(const std::string& keyName) override
    {
        if (!isOpen() || !useButtonState_)
            return false;

        if (keyName == "LeftMouseButton")
            return device_->left_active.load();
        if (keyName == "RightMouseButton")
            return device_->right_active.load();
        if (keyName == "MiddleMouseButton")
            return device_->middle_active.load();
        if (keyName == "X1MouseButton")
            return device_->side1_active.load();
        if (keyName == "X2MouseButton")
            return device_->side2_active.load();
        return false;
    }
    // Button roles come from the configured hotkeys through keyPressed() above.
    // Publishing raw device state here would bypass that config (e.g. mouse5
    // would always aim regardless of button_targeting). Same approach as KmboxNet.
    bool aimingActive() const override { return false; }
    bool shootingActive() const override { return false; }
    bool zoomingActive() const override { return false; }
    MakcuConnection* makcu() override { return device_.get(); }

private:
    std::unique_ptr<MakcuConnection> device_;
    bool useButtonState_ = false;
};
}

std::optional<MouseInputMethod> ParseMouseInputMethod(const std::string& method)
{
    if (method == "OFF") return MouseInputMethod::Disabled;
    if (method == "FERRUM_SERIAL") return MouseInputMethod::FerrumSerial;
    if (method == "FERRUM_LEGACY") return MouseInputMethod::FerrumLegacy;
    if (method == "FERRUM") return MouseInputMethod::Ferrum;
    if (method == "CATBOX_NATIVE") return MouseInputMethod::CatBoxNative;
    if (method == "CATBOX_KM_NET") return MouseInputMethod::CatBoxKmNet;
    if (method == "KMBOX_NET")
        return MouseInputMethod::KmboxNet;
    return std::nullopt;
}

std::string MouseInputMethodName(MouseInputMethod method)
{
    switch (method)
    {
    case MouseInputMethod::FerrumSerial: return "FERRUM_SERIAL";
    case MouseInputMethod::FerrumLegacy: return "FERRUM_LEGACY";
    case MouseInputMethod::Ferrum: return "FERRUM";
    case MouseInputMethod::CatBoxNative: return "CATBOX_NATIVE";
    case MouseInputMethod::CatBoxKmNet: return "CATBOX_KM_NET";
    case MouseInputMethod::KmboxNet: return "KMBOX_NET";
    case MouseInputMethod::Disabled:
    default:
        return "OFF";
    }
}

std::unique_ptr<IMouseInput> CreateMouseInputDevice(const Config& config)
{
    const MouseInputMethod method = ParseMouseInputMethod(config.input_method).value_or(MouseInputMethod::Disabled);
    switch (method)
    {
    case MouseInputMethod::FerrumSerial:
        return std::make_unique<ferrum::SerialInput<>>(config.ferrum_serial_port, false, 115200);
    case MouseInputMethod::FerrumLegacy:
        return std::make_unique<ferrum::SerialInput<>>(config.ferrum_legacy_port, true, config.ferrum_legacy_baud);
    case MouseInputMethod::Ferrum:
        return std::make_unique<KmboxNetMouseInput>("FERRUM", config.ferrum_ip, config.ferrum_port, config.ferrum_uuid);
    case MouseInputMethod::CatBoxNative:
        return std::make_unique<CatBoxV1::Input>(config.cat_native_ip, config.cat_native_port, config.cat_native_uuid);
    case MouseInputMethod::CatBoxKmNet:
        return std::make_unique<KmboxNetMouseInput>("CATBOX_KM_NET", config.catbox_ip, config.catbox_port, config.catbox_uuid);
    case MouseInputMethod::KmboxNet:
        return std::make_unique<KmboxNetMouseInput>("KMBOX_NET", config.kmbox_net_ip, config.kmbox_net_port, config.kmbox_net_uuid);
    case MouseInputMethod::Disabled:
    default:
        return std::make_unique<DisabledMouseInput>();
    }
}
