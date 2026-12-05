#pragma once
#include <stdint.h>
// MAC of the GATEWAY board. Flash the gateway first: it prints "[GW] MAC = AA:BB:..." on boot.
// Do NOT use the broadcast address FF:FF:FF:FF:FF:FF: broadcast frames are never ACKed, so the
// send callback always reports success and the channel-hopping below can never trigger.
static const uint8_t GW_MAC[6] = {0xa4, 0xcb, 0x8f, 0xe5, 0xd4, 0xe8};   // TODO
