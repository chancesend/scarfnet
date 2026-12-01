#pragma once

#include "defines.h"
#include "sync_controller.h"
#include "builtin_led.h"
#include "loop_load.h"
#include "Mesh.h"
#include "ObservableButton.h"
#include "OtaManager.h"
#include "patterns.h"
#include "PatternManager.h"

#include <TaskScheduler.h>
#include <Arduino.h>
#include <FastLED.h>
#include <Preferences.h>

#include <memory>
#include <string>

// ESP-NOW callbacks fire on the WiFi task and are queued in Mesh's ring buffer.
// By the time any callback reaches Scarf (via _receivedCb / _joinedCb / _leftCb),
// it has already been dispatched on the loop task inside Mesh::update(). All Scarf
// state access is therefore single-threaded.

namespace Scarfnet
{

template<typename T, typename... Args>
std::unique_ptr<T> make_unique(Args&&... args)
{
    return std::unique_ptr<T>(new T(std::forward<Args>(args)...));
}

// Top-level coordinator: wires Mesh, button, patterns and OTA together. Call
// setup() once, then loop() or otaLoop() every iteration per isInOtaMode().
class Scarf
{
public:
    Scarf();

    void setup();
    void loop();
    void otaLoop();

    bool isInOtaMode() const { return _otaManager && _otaManager->isActive(); }

private:
    // Renders the current pattern; returns the strip brightness to show it at.
    uint8_t showLEDs();
    // The built-in LED's indicator colour for this frame.
    CRGB builtInLedColor();
    void writeBuiltinLed(CRGB color);
    void updateTime();
    void processEvent(const ObservableButton::Event& event);

    void sendMessage();
    void scheduleRebroadcast();
    Rnd  recordLocalPress();
    void onNodeJoined(Mesh::NodeId nodeId);
    void onNodeLeft(Mesh::NodeId nodeId);
    void onReceived(const HeartbeatPacket& pkt);

    void logLoopLoad();

    Mesh::TimeMs _timeMsec                  {0};

    TickType_t _lastFrameTick               {0};
    LoopLoad   _loopLoad;
    int64_t    _loopLoadSinceUs             {0};
    uint32_t   _idleRunSinceUs              {0};

    ObservableButton _nextPatternButton;

    // Timed on local millis(), so a mesh clock jump can't cut it short.
    FlashBurst _unknownPatternAlarm {kUnknownPatternFlashCount, kUnknownPatternFlashHalfPeriodMs};
    FlashBurst _patternPressFlash   {1, kPatternPressFlashMs};

    NodeFlashTable _nodeFlashes;

    Preferences _preferences;

    Task _taskSendMessage;
    Task _taskLogMemory;
    Task _taskBurstSync;
    Task _taskRebroadcast;

    SyncController _sync;

    Leds _ledsReal;
    Leds _builtinLED;
    CLEDController* _builtinLedController {nullptr};
    // Last colour sent to the built-in LED (see writeBuiltinLed).
    CRGB _builtinLedColor;
    bool _builtinLedWritten {false};
    CLEDController* _stripController      {nullptr};

    Scheduler _userScheduler;

    std::unique_ptr<Mesh>       _mesh;
    std::unique_ptr<OtaManager> _otaManager;

    PatternManager::Ptr _patternManager;
};

}
