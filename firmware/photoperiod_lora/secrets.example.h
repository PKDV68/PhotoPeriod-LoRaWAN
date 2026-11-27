// Copy this file to secrets.h and fill in the values from your TTN end device page.
// secrets.h is listed in .gitignore, so your AppKey never ends up on GitHub.
#pragma once
#include <stdint.h>

uint64_t joinEUI = 0x0000000000000000;   // all zeros is fine for TTN
uint64_t devEUI  = 0x0000000000000000;   // from the TTN console (MSB)
uint8_t appKey[16] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                       0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };   // from the TTN console (MSB), keep secret
