# TODO

- [ ] Upgrade to recent version of ESP-IDF and Arduino frameworks

## Pattern enhancements
- [ ] Add a couple of modes that attempt to do "swarming" logic by taking into account time-of-arrival delays between scarves, so that the LED patterns are not all the same (they are either offset in time, or do slightly different patterns for interesting visual effects)
    - [ ] Add very slight delay of secondary nodes when playing received pattern?
    - [ ] Can we make all the scarves extensions of the same pattern?

- [ ] RSSI per peer: copy `info->rx_ctrl` (RSSI, noise floor, channel) from the ESP-NOW recv callback into the rx queue entry
    - [ ] Log RSSI, noise floor, and channel per received packet
    - [ ] Proximity glow test pattern (not in the regular rotation): brighten/shift hue as peers get closer, with EMA smoothing and hysteresis on coarse RSSI buckets
    - [ ] Probably needs a faster beacon (0.5–1 s) while the pattern is active; 5 s heartbeats are too slow to feel responsive

- [ ] Refactor the patterns so that the interfaces are more modular
    - [ ] Change the debug pattern context info so that it's not so specialized

- [ ] What other interesting patterns/modes can we implement using completely unique methods of light visualizations? ie, turns out the debug pattern is super fun and interesting when you have a ton of scarves, and it operates via a completely different method than the other patterns

## Physical upgrades
- [ ] Overall LED brightness effected by flashes due to current limiting - can this be fixed with a capacitor?
- [ ] Let's just solder and heat-shrink the connector to the LED strip 

## Investigations

- [ ] Investigate running on Zigbee/Thread (would require an upgraded ESP32)
- [ ] Figure out if there's a better way to form the network ad-hoc via button presses

## Tools
- [ ] Network visualizer on the Mac (Python script, local HTML server, or similar) that connects to a USB-attached scarf and shows the mesh: peers, heartbeats and pattern changes as they happen, events (joins/leaves, presses, OTA), and per-peer RSSI/noise floor over time

## LedFx integration (bridge node)
- [ ] Bridge node: a separate ESP32 that LedFx drives as one DDP device (16 scarves × 25 px = 400 px, or one segment per scarf), relaying frames to the scarves over ESP-NOW
    - [ ] 30 fps; stamp each frame with network time so scarves play it in sync despite jitter
    - [ ] Per-scarf mode: one small packet per scarf (its 25 px) instead of every pixel to everyone, to keep ESP-NOW airtime well below saturation
    - [ ] Raise the ESP-NOW data rate (`esp_now_set_peer_rate_config`, per peer in IDF 5) and check heartbeats still get through alongside the stream
    - [ ] Scarf side: new message type next to the heartbeat, and an "external frame" pattern in PatternManager that falls back to normal patterns when frames stop
    - [ ] Map scarves to segments (by node ID) so LedFx can address each one
    - [ ] Extension: the bridge sends music features instead of pixels (beat, energy, frequency band levels); scarves render audio-reactive versions of their own patterns from them

## Refactoring
- [ ] Consistency: pattern functions take `int32_t timeMs` (negative after 24.8 days), add `__attribute__((format(printf,1,2)))` to `log()`
- [ ] Join bursts: every peer sends 3 heartbeats per join; consider having only one or two random peers respond

# Actual testing up at Burning Man
## Bugs found
- [ ] Can get into a state where 1 scarf isn't updating any of the others on button push, but is changing its own pattern (so we know it isn't crashed). This is fixed on reset of that scarf

