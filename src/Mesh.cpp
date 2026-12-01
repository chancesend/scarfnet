#include "Mesh.h"

#if SCARFNET_EMBEDDED

#include "config.h"
#include "clock_sync.h"
#include "log.h"

#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_timer.h>
#include <esp_mac.h>
#include <Arduino.h>
#include <cstring>

namespace Scarfnet {

// Singleton pointer used by the static ESP-NOW callback.
static Mesh* gMeshInstance = nullptr;

static constexpr uint8_t kBroadcastMac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};


// ─── Helpers ────────────────────────────────────────────────────────────────

/*static*/ Mesh::NodeId Mesh::macToNodeId(const uint8_t* mac) {
    return ((uint32_t)mac[2] << 24) | ((uint32_t)mac[3] << 16) |
           ((uint32_t)mac[4] <<  8) |  (uint32_t)mac[5];
}

Mesh::TimeMs Mesh::timeMs() const {
    return timeMsAt(millis());
}

// ─── Lifecycle ──────────────────────────────────────────────────────────────

void Mesh::begin() {
    gMeshInstance = this;

    uint8_t mac[6];
    // From eFuse: valid before WiFi starts (WiFi.macAddress() writes nothing
    // until the network interface exists).
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    _nodeId = macToNodeId(mac);
    Scarfnet::log("[MESH] node ID %u  MAC %02X:%02X:%02X:%02X:%02X:%02X",
                  _nodeId, mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    // STA mode without connecting — required for ESP-NOW to function.
    WiFi.mode(WIFI_STA);
    WiFi.disconnect(false);

    // Fix the channel so all scarves can hear each other.
    esp_wifi_set_channel(kEspNowChannel, WIFI_SECOND_CHAN_NONE);

    if (esp_now_init() != ESP_OK) {
        Scarfnet::log("[MESH] esp_now_init() FAILED — restarting");
        logFlush(kLogFlushTimeoutMs);
        delay(kEspNowInitFailRestartMs);
        ESP.restart();
    }

    esp_now_register_recv_cb(Mesh::espNowRecvCb);

    // Register the broadcast peer so esp_now_send() accepts FF:FF:FF:FF:FF:FF.
    esp_now_peer_info_t peer = {};
    memcpy(peer.peer_addr, kBroadcastMac, 6);
    peer.channel = kEspNowChannel;
    peer.encrypt = false;
    if (esp_now_add_peer(&peer) != ESP_OK) {
        Scarfnet::log("[MESH] failed to add broadcast peer");
    }

    Scarfnet::log("[MESH] ESP-NOW ready on channel %u", kEspNowChannel);
}

// ─── Loop ───────────────────────────────────────────────────────────────────

void Mesh::update() {
    RxEntry entry;
    while (_rxQueue.pop(entry))
        handleReceived(entry.mac, entry.data, entry.len, entry.signal);

    // Drops are counted in espNowRecvCb and logged here: Serial is unsafe
    // inside its critical section.
    uint32_t dropped = _rxQueue.takeDropped();
    if (dropped)
        Scarfnet::log("[MESH] rx queue full — %u packet(s) dropped", (unsigned)dropped);

    _tracker.checkTimeouts(millis(), kNodeTimeoutMs, [this](NodeId nodeId) {
        Scarfnet::log("[MESH] node %u timed out (peers: %u)", nodeId, (unsigned)_tracker.count());
        _delayGate.forget(nodeId);
        if (_leftCb) _leftCb(nodeId);
    });
}

// ─── ESP-NOW callback (WiFi task) ───────────────────────────────────────────

/*static*/ void Mesh::espNowRecvCb(const esp_now_recv_info_t* info, const uint8_t* data, int len) {
    Mesh* self = gMeshInstance;
    if (!self) return;

    int copyLen = len < HeartbeatFramer::kMaxWireLen ? len : HeartbeatFramer::kMaxWireLen;
    self->_rxQueue.push([&](RxEntry& slot) {
        memcpy(slot.mac,  info->src_addr, 6);
        memcpy(slot.data, data, copyLen);
        slot.len = copyLen;
        slot.signal = {(int8_t)info->rx_ctrl->rssi, (int8_t)info->rx_ctrl->noise_floor,
                       (uint8_t)info->rx_ctrl->channel, esp_timer_get_time()};
    });
}

// ─── Receive (loop task) ────────────────────────────────────────────────────

void Mesh::handleReceived(const uint8_t* mac, const uint8_t* data, int len, const RxSignal& signal) {
    HeartbeatPacket pkt = {};
    if (!HeartbeatFramer::decode(data, len, pkt)) {
        if (kVerboseLogging)
            Scarfnet::log("[MESH][RCV] invalid packet (%d bytes) — ignoring", len);
        return;
    }

    Scarfnet::log("[MESH][RX] node=%u rssi=%d nf=%d ch=%u net=%u ver=%u pattern=%s ci=%u ti=%u beat=%u",
                  macToNodeId(mac), signal.rssiDbm, signal.noiseFloorDbm, signal.channel,
                  pkt.scarfNetId, pkt.version, pkt.pattern, pkt.changeIndex, pkt.tempoIndex, pkt.beatIntervalMs);

    if (pkt.scarfNetId != _scarfNetId) {
        if (kVerboseLogging)
            Scarfnet::log("[MESH][RCV] scarfNetId mismatch (got %u, ours %u) — dropped",
                          pkt.scarfNetId, _scarfNetId);
        return;
    }

    NodeId nodeId = macToNodeId(mac);
    TimeMs now    = millis();

    bool isNew = _tracker.saw(nodeId, now);

    // Skip samples delayed in transit (delay_gate.h). Warmup and clock-domain
    // jumps (far out of range) always go through.
    const TimeDiffMs err = _clock.sampleError(pkt.currentTimeMs, signal.arrivalUs);
    const bool inRange   = _clock.isWarmedUp() && err <= kClockMaxDeviationMs && err >= -kClockMaxDeviationMs;
    const bool delayed   = inRange && !_delayGate.accept(nodeId, err);
    if (!delayed)
        updateClock(pkt.currentTimeMs, signal.arrivalUs);

    if (kVerboseLogging)
        Scarfnet::log("[MESH][RCV node %u] ver=%u pattern=%s ci=%u rnd=%u ti=%u beat=%u/%u peerTime=%u myTime=%u",
                      nodeId, pkt.version, pkt.pattern, pkt.changeIndex, pkt.globalRandomizer,
                      pkt.tempoIndex, pkt.beatIntervalMs, pkt.beatPhaseMs, pkt.currentTimeMs, timeMs());

    if (isNew) {
        Scarfnet::log("[MESH] node %u joined ver=%u (peers: %u)", nodeId, pkt.version, (unsigned)_tracker.count());
        if (_joinedCb) _joinedCb(nodeId);
    }

    if (_receivedCb) _receivedCb(pkt);
}

// ─── Clock sync ─────────────────────────────────────────────────────────────

void Mesh::updateClock(TimeMs pktCurrentTimeMs, int64_t arrivalUs) {
    TimeDiffMs rawDelta = timeDiff(pktCurrentTimeMs, ClockSync::localMsAtSend(arrivalUs));
    TimeDiffMs before   = _clock.offset;

    switch (_clock.updateFromArrival(pktCurrentTimeMs, arrivalUs, millis())) {
        case ClockSync::Action::Warmup:
            Scarfnet::log("[SYNC] warmup %d/%d offset=%dms",
                          _clock.samples, kClockWarmupSamples, (int)rawDelta);
            break;
        case ClockSync::Action::JumpAhead:
            Scarfnet::log("[SYNC] peer clock %dms ahead — jumping to it",
                          (int)offsetDiff(rawDelta, before));
            break;
        case ClockSync::Action::IgnoreBehind:
            Scarfnet::log("[SYNC] peer clock %dms behind — ignored (it will jump to ours)",
                          (int)offsetDiff(before, rawDelta));
            break;
        case ClockSync::Action::Track:
            if (kVerboseLogging)
                Scarfnet::log("[SYNC] offset=%dms raw=%dms", (int)_clock.offset, (int)rawDelta);
            break;
    }
}

// ─── Send ───────────────────────────────────────────────────────────────────

void Mesh::broadcast(const HeartbeatPacket& pkt) {
    HeartbeatPacket stamped = pkt;
    stamped.scarfNetId = _scarfNetId;
    int wireLen = 0;
    const uint8_t* wireData = HeartbeatFramer::encode(stamped, wireLen);
    esp_err_t result = esp_now_send(kBroadcastMac, wireData, (size_t)wireLen);
    if (result != ESP_OK) {
        Scarfnet::log("[MESH][SND] esp_now_send error %d", (int)result);
    }
}

} // namespace Scarfnet

#endif // SCARFNET_EMBEDDED
