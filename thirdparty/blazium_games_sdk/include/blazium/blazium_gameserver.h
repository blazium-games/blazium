// blazium_gameserver.h — dedicated-server entry. Do not call BlaziumAPI_Init in the same process.
#pragma once

#include "blazium_api_common.h"
#include "iblaziumgameserver.h"

#ifndef BLAZIUM_API_EXPORTS
inline EBlaziumAPIInitResult BlaziumGameServer_InitEx(uint16_t game_port, const char *version, BlaziumErrMsg *p_out_err_msg) {
	return BlaziumGameServer_InitFlat(game_port, version, p_out_err_msg);
}

inline bool BlaziumGameServer_Init(uint16_t game_port, const char *version) {
	return BlaziumGameServer_InitEx(game_port, version, nullptr) == k_EBlaziumAPIInitResult_OK;
}
#endif
