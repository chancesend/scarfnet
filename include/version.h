#pragma once

#include <stdint.h>

// Firmware version, stamped into heartbeats and the OTA SSID; scarves OTA to
// any higher version they see. Increment before each OTA flash. 200 = v2.00.
// Kept on its own line in its own header so tools can read it with a regex.
const uint16_t kScarfVersion = 200;
