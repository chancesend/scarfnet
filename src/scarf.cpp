#include "scarf.h"

#include "config.h"
#include "version.h"
#include "defines.h"
#include "patterns.h"
#include "palettes.h"
#include "log.h"
#include "sync_state.h"
#include "builtin_led.h"
#include "heartbeat_builder.h"

namespace Scarfnet
{

// Persisted in NVS under the "scarfNet" namespace and survives USB/OTA firmware
// updates. Renaming the key or namespace silently resets every scarf's LED type.
static const char* const kLedTypeString = "ledType";

// Run time of the idle task on the calling core, in µs (FreeRTOS run-time
// stats count on esp_timer). Wraps every ~71 min; differences stay valid.
static uint32_t idleRunTimeUs()
{
    return (uint32_t)ulTaskGetIdleRunTimeCounterForCore(xPortGetCoreID());
}

Scarf::Scarf() :
    _patternManager(std::make_shared<Scarfnet::PatternManager>()),
    _nextPatternButton(&_userScheduler, kButtonPin),
    _taskSendMessage(kHeartbeatIntervalMs, TASK_FOREVER,
        [this]() { sendMessage(); }),
    _taskLogMemory(kMemLogIntervalMs, TASK_FOREVER,
        [this]() { logLoopLoad(); }),
    _taskBurstSync(kBurstSyncIntervalMs, TASK_ONCE,
        [this]() { sendMessage(); }),
    _taskRebroadcast(0, TASK_ONCE,
        [this]() { sendMessage(); })
{
    Scarfnet::log("Scarf::Scarf()");
}

void Scarf::sendMessage()
{
    HeartbeatPacket pkt = buildHeartbeat(_mesh->nodeId(), _mesh->timeMs(), _sync.state(),
                                         _patternManager->getCurrentPattern(), _sync.tempo());
    _mesh->broadcast(pkt);

    // Jitter the next interval so nodes on identical boot schedules drift apart.
    TimeDiffMs jitter = (TimeDiffMs)random(kHeartbeatJitterMs * 2 + 1) - (TimeDiffMs)kHeartbeatJitterMs;
    _taskSendMessage.setInterval(kHeartbeatIntervalMs + jitter);
    // This scarf's own state, once per heartbeat, so a monitor that attaches
    // mid-session (without resetting the scarf) has it within seconds.
    Scarfnet::log("[MESH][TX] node=%u ver=%u pattern=%s ci=%u ti=%u beat=%u tap=%d peers=%u heap=%u mesh=%u rate=%dppm",
                  pkt.id, pkt.version, pkt.pattern, pkt.changeIndex, pkt.tempoIndex,
                  pkt.beatIntervalMs, (int)_sync.tempo().tapMode, (unsigned)_mesh->nodeCount(),
                  (unsigned)ESP.getFreeHeap(), pkt.currentTimeMs, _mesh->rateCorrectionPpm());
    if (kVerboseLogging)
        Scarfnet::log("[SND] id=%u pattern=%s ci=%u time=%u rnd=%u ti=%u beat=%u/%u ver=%u",
                      pkt.id, pkt.pattern, pkt.changeIndex, pkt.currentTimeMs,
                      pkt.globalRandomizer, pkt.tempoIndex, pkt.beatIntervalMs, pkt.beatPhaseMs,
                      pkt.version);
}

void Scarf::onNodeJoined(Mesh::NodeId nodeId)
{
    Scarfnet::log("[SCARF] node %u joined (%u peers)", nodeId, (unsigned)_mesh->nodeCount());
    _taskBurstSync.setIterations(kBurstSyncCount);
    _taskBurstSync.enableDelayed(kBurstSyncIntervalMs + (unsigned long)random(kBurstSyncJitterMs + 1));
}

void Scarf::onNodeLeft(Mesh::NodeId nodeId)
{
    Scarfnet::log("[SCARF] node %u left (%u peers)", nodeId, (unsigned)_mesh->nodeCount());
}

// Push a freshly accepted state onward without waiting for the next heartbeat.
void Scarf::scheduleRebroadcast()
{
    _taskRebroadcast.restartDelayed((unsigned long)random(kRebroadcastJitterMs + 1));
}

void Scarf::onReceived(const HeartbeatPacket& pkt)
{
    _nodeFlashes.record(pkt.id, _timeMsec);

    const std::string currentPattern = _patternManager->getCurrentPattern();
    const auto r = _sync.receive(pkt, currentPattern.c_str(), [this](const char* pattern, Rnd randomizer) {
        return _patternManager->changePatternFromString(pattern, randomizer);
    });
    const SyncState& local = _sync.state();

    switch (r.tempo) {
        case TempoSync::Result::Ignored:
            break;
        case TempoSync::Result::TakenOver:
            Scarfnet::log("[SCARF][TEMPO] node %u took over tap-tempo (ti=%u interval=%u) — leaving tap mode",
                          pkt.id, pkt.tempoIndex, pkt.beatIntervalMs);
            break;
        case TempoSync::Result::Adopted:
            Scarfnet::log("[SCARF][TEMPO] adopting ti=%u interval=%u from node %u",
                          pkt.tempoIndex, pkt.beatIntervalMs, pkt.id);
            break;
        case TempoSync::Result::Realigned: {
            TimeDiffMs shift = _sync.tempo().lastRealignMs;
            if (kVerboseLogging || shift >= kBeatRealignLogMs || shift <= -kBeatRealignLogMs)
                Scarfnet::log("[SCARF][TEMPO] realigned beat %+dms toward node %u", (int)shift, pkt.id);
            break;
        }
    }

    switch (r.decision) {
        case UpdateDecision::Ignore:
            break;
        case UpdateDecision::FreshBoot:
            Scarfnet::log("[SCARF][RCV] node %u just booted (no press seen yet) — it will adopt ours (ci=%u)",
                          pkt.id, local.changeIndex);
            break;
        case UpdateDecision::RejectDiffering:
            Scarfnet::log("[SCARF][RCV] STUCK? rejected differing pattern=%s from node %u — "
                          "incoming (ci=%u rnd=%u by=%u) not newer than local "
                          "(ci=%u rnd=%u by=%u pattern=%s)",
                          pkt.pattern, pkt.id,
                          pkt.changeIndex, pkt.globalRandomizer, pkt.lastPressId,
                          local.changeIndex, local.randomizer, local.lastPressId,
                          currentPattern.c_str());
            break;
        case UpdateDecision::Accept:
            if (r.unknownPattern) {
                Scarfnet::log("[SCARF][RCV] REJECTED unknown pattern=%s from node %u ver=%u (ours ver=%u)",
                              pkt.pattern, pkt.id, pkt.version, kScarfVersion);
                _unknownPatternAlarm.trigger(millis());
            } else {
                Scarfnet::log("[SCARF][RCV] accepted pattern=%s randomizer=%u ci=%u from node %u",
                              pkt.pattern, pkt.globalRandomizer, pkt.changeIndex, pkt.id);
            }
            break;
    }

    if (r.rebroadcast)
        scheduleRebroadcast();
}

void Scarf::setup()
{
    Scarfnet::log("Scarf::setup()");

    _builtinLED.resize(kNumBuiltinLeds);
    _builtinLedController = &FastLED.addLeds<M5_INTERNAL_TYPE, kBuiltinLedPin>(_builtinLED.data(), _builtinLED.size());
    _builtinLedController->setEnabled(false);  // sent only by writeBuiltinLed

    _otaManager = make_unique<OtaManager>(kButtonPin, [this](CRGB color) { writeBuiltinLed(color); });
    if (_otaManager->checkBootTrigger())
        return;

    setCpuFrequencyMhz(kCpuFrequencyMhz);
    Scarfnet::log("CPU %u MHz", (unsigned)getCpuFrequencyMhz());

    _preferences.begin("scarfNet", false);
    bool isLedTypeSet = _preferences.isKey(kLedTypeString);
    if (!isLedTypeSet) {
        _preferences.putInt(kLedTypeString, kLedType_Amazon);
        Scarfnet::log("LED type not set, defaulting to %i", kLedType_Amazon);
    }
    int ledType = _preferences.getInt(kLedTypeString, kLedType_Amazon);
    static const char* const kLedTypeNames[] = { "Adafruit", "Amazon", "Bike" };
    const char* ledTypeName = (ledType >= 0 && ledType < kLedType_Count)
                              ? kLedTypeNames[ledType] : "Unknown";
    Scarfnet::log("LED type %i (%s) loaded", ledType, ledTypeName);

    _mesh = make_unique<Mesh>();
    _mesh->begin();
    _mesh->onReceived([this](const HeartbeatPacket& pkt) { onReceived(pkt); });
    _mesh->onNodeJoined([this](NodeId id) { onNodeJoined(id); });
    _mesh->onNodeLeft( [this](NodeId id) { onNodeLeft(id); });

    _nextPatternButton.setup();
    _nextPatternButton.addObserver([this](const ObservableButton::Event& event)
                                   { processEvent(event); });

    _ledsReal.resize(kNumLeds);
    switch (ledType) {
        case kLedType_Adafruit:
            _stripController = &FastLED.addLeds<ADAFRUIT, kLedPin>(_ledsReal.data(), _ledsReal.size());
            break;
        case kLedType_Bike:
            _stripController = &FastLED.addLeds<BIKE, kLedPin>(_ledsReal.data(), _ledsReal.size());
            break;
        case kLedType_Amazon:
        default:
            _stripController = &FastLED.addLeds<AMAZON, kLedPin>(_ledsReal.data(), _ledsReal.size());
            break;
    }

    FastLED.setMaxPowerInMilliWatts(kBoardPowerLimitMw);
    // Send both LEDs in one frame, once, so FastLED's RMT driver creates a
    // channel for each pin. Otherwise the two sends share one channel, and
    // the driver deletes and rebuilds it on every switch between pins.
    _builtinLedController->setEnabled(true);
    FastLED.show();
    _builtinLedController->setEnabled(false);

    _userScheduler.addTask(_taskSendMessage);
    _taskSendMessage.enable();

    _userScheduler.addTask(_taskLogMemory);
    _taskLogMemory.enable();

    _userScheduler.addTask(_taskBurstSync);
    _userScheduler.addTask(_taskRebroadcast);

    // FastLED's generator starts identically on every board; seed it now that
    // the radio is on and esp_random() draws real entropy.
    random16_set_seed((uint16_t)esp_random());
    _loopLoadSinceUs = esp_timer_get_time();
    _idleRunSinceUs  = idleRunTimeUs();
    Scarfnet::log("Scarf::setup() done");
}

// A local press that changes the look: claim the next change index with a
// fresh randomizer. Returns the randomizer to apply.
Rnd Scarf::recordLocalPress()
{
    Rnd randomizer = (Rnd)esp_random();
    _patternPressFlash.trigger(millis());
    _sync.localPress(_mesh->timeMs(), _mesh->nodeId(), randomizer);
    Scarfnet::log("[SCARF] local press → randomizer=%u ci=%u", randomizer, _sync.state().changeIndex);
    return randomizer;
}

void Scarf::processEvent(const ObservableButton::Event& event)
{
    switch (event)
    {
        case ObservableButton::Event::eDown:
        {
            if (_sync.tempo().tapMode) {
                const uint32_t downMs = _nextPatternButton.lastDownMs();
                _sync.tap(downMs, _mesh->timeMsAt(downMs));
                const TempoSync& t = _sync.tempo();
                Scarfnet::log("eDown (tap-tempo) interval=%ums active=%d ti=%u early=%ums",
                    t.tempo.beatIntervalMs(), (int)t.tempo.isActive(), t.index,
                    (unsigned)(millis() - downMs));
                _taskSendMessage.forceNextIteration();
            }
            break;
        }
        case ObservableButton::Event::ePress:
        {
            if (!_sync.tempo().tapMode) {
                _patternManager->incrementPattern(recordLocalPress());
                _taskSendMessage.forceNextIteration();
            }
            break;
        }
        case ObservableButton::Event::eLongPress:
        {
            if (kTapTempoOnLongPress) {
                _sync.toggleTapMode();
                Scarfnet::log("eLongPress → tap-tempo %s ti=%u",
                    _sync.tempo().tapMode ? "ON" : "OFF", _sync.tempo().index);
            } else {
                _patternManager->samePatternDifferentRandomizer(recordLocalPress());
            }
            _taskSendMessage.forceNextIteration();
            break;
        }
        case ObservableButton::Event::eExtraLongPress:
        {
            auto ledType = _preferences.getInt(kLedTypeString, kLedType_Amazon);
            ledType = (ledType + 1) % kLedType_Count;
            _preferences.putInt(kLedTypeString, ledType);
            Scarfnet::log("eExtraLongPress — LED type → %i, restarting", ledType);
            logFlush(kLogFlushTimeoutMs);
            ESP.restart();
            break;
        }
    }
}

void Scarf::loop()
{
    const int64_t passStartUs = esp_timer_get_time();

    _userScheduler.execute();
    _mesh->update();
    updateTime();
    _otaManager->autoUpdateTick(_sync.newerVersionSeen());

    {
        const uint8_t stripBrightness = showLEDs();
        // FastLED switches dithering off whenever its measured frame rate is
        // under 100 fps (including at startup, when it reads 0) and never
        // switches it back on; turn it back on once we're refreshing fast enough.
        if (FastLED.getFPS() >= FL_DITHER_ENABLE_MIN_REFRESH_HZ && _stripController->getDither() != BINARY_DITHER)
            _stripController->setDither(BINARY_DITHER);
        writeBuiltinLed(builtInLedColor());
        FastLED.show(stripBrightness);  // power limiter and dithering apply on top
    }
    EVERY_N_MILLISECONDS(kPaletteBlendRateMs)
    {
        _patternManager->blendPalette(_timeMsec);
    }

    // Block until the next frame: the CPU idles instead of spinning, and every
    // pass is one frame. Packets keep their arrival time (stamped in the
    // receive callback) while they wait in the rx queue.
    const uint32_t busyUs = (uint32_t)(esp_timer_get_time() - passStartUs);
    if (_lastFrameTick == 0) _lastFrameTick = xTaskGetTickCount();
    const bool onTime = xTaskDelayUntil(&_lastFrameTick, pdMS_TO_TICKS(kLedRefreshRateMs)) == pdTRUE;
    // After a stall, restart the schedule from now rather than running frames
    // back to back to catch up.
    if (!onTime) _lastFrameTick = xTaskGetTickCount();
    _loopLoad.record(busyUs, !onTime);
}

void Scarf::logLoopLoad()
{
    const int64_t nowUs = esp_timer_get_time();
    const uint64_t elapsedUs = (uint64_t)(nowUs - _loopLoadSinceUs);
    // The loop's core is busy whenever its idle task isn't running. A pass's
    // wall time also counts time blocked waiting on LED sends, so it overstates.
    const uint32_t idleRunUs = idleRunTimeUs();
    const uint32_t cpuPermille = cpuLoadPermille(idleRunUs - _idleRunSinceUs, elapsedUs);
    _idleRunSinceUs = idleRunUs;
    Scarfnet::log("[MEM] free: %u  min-free: %u  loop: cpu=%u.%u%% pass avg=%uus max=%uus overruns=%u clock=%uMHz",
                  ESP.getFreeHeap(), ESP.getMinFreeHeap(),
                  cpuPermille / 10, cpuPermille % 10,
                  _loopLoad.avgBusyUs(), _loopLoad.maxBusyUs, _loopLoad.overruns,
                  (unsigned)getCpuFrequencyMhz());
    _loopLoad.reset();
    _loopLoadSinceUs = nowUs;
}

void Scarf::updateTime()
{
    _timeMsec = _mesh->timeMs();
}

// The built-in LED is sent on its own and only when its colour changes (a few
// times per sync blink): every send occupies FastLED's RMT output and slows
// the strip's next show(). It's kept disabled and black otherwise, so FastLED's
// power limiter counts only its dark current — a lit indicator would dim the
// strip. (A second RMT driver, e.g. the core's rgbLedWrite(), slows the strip
// even more, idle or not.)
void Scarf::writeBuiltinLed(CRGB color)
{
    if (_builtinLedWritten && color == _builtinLedColor) return;
    for (auto& led : _builtinLED) led = color;
    _builtinLedController->setEnabled(true);
    _builtinLedController->showLeds(255);  // levels are set per indicator
    _builtinLedController->setEnabled(false);
    for (auto& led : _builtinLED) led = CRGB::Black;
    _builtinLedColor   = color;
    _builtinLedWritten = true;
}

CRGB Scarf::builtInLedColor()
{
    uint32_t now = millis();
    const TempoSync& tempo = _sync.tempo();
    IndicatorState state {
        .alarmActive      = _unknownPatternAlarm.isActive(now),
        .alarmOn          = _unknownPatternAlarm.isOn(now),
        .pressFlashOn     = _patternPressFlash.isOn(now),
        .tapTempoMode     = tempo.tapMode,
        .tempoActive      = tempo.tempo.isActive(),
        .beatIntervalMs   = tempo.tempo.beatIntervalMs(),
        .beatPhaseMs      = tempo.tempo.beatPhaseMs(_timeMsec),
        .meshTimeMs       = _timeMsec,
        .newerVersionSeen = _sync.newerVersionSeen(),
    };
    return builtinLedColor(state);
}

uint8_t Scarf::showLEDs()
{
    NodeInfo nodeInfo {
        .nodeId = _mesh->nodeId(),
        .lastPressId = _sync.state().lastPressId,
        .flashes = _nodeFlashes.entries,
        .flashCount = _nodeFlashes.count
    };
    
    return _patternManager->runCurrentPattern(
        _ledsReal, 
        _mesh->timeMs(), 
        _sync.tempo().tempo.beatInfo(_timeMsec),
        nodeInfo);
}

void Scarf::otaLoop()
{
    _otaManager->loop();
}

} // namespace Scarfnet
