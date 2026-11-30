#pragma once

#include <stdint.h>

// Firmware version, stamped into heartbeats and the OTA SSID; scarves OTA to
// any higher version they see. Increment before each OTA flash. Digits read
// as major.minor.patch: 201 = v2.0.1.
// Kept on its own line in its own header so tools can read it with a regex.
const uint16_t kScarfVersion = 206;
