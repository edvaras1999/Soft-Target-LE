// SKSEGlobals.cpp — minimal SKSE LE globals (1.9.32)
#include "common/ITypes.h"

class PlayerCharacter;

// Same address used by SKSE LE's skse/GameAPI.cpp for runtime 1.9.32
PlayerCharacter** g_thePlayer = (PlayerCharacter**)0x01B2E8E4;