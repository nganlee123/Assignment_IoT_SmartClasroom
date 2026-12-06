#pragma once
#include <stdint.h>
// OPTIONAL lock. The node now finds its gateway by itself (pairing, see main.cpp), so no MAC has to be
// copied by hand any more. Leave all zeros to accept any gateway that answers with the right
// ESPNOW_PAIR_KEY. Put the gateway's MAC here (as printed by "[GW] MAC ..." for the interface in use)
// only if several gateways share the lab and you want this node to ignore the others.
static const uint8_t GW_MAC_LOCK[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
