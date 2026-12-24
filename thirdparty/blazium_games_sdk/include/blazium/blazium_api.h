// blazium_api.h — client entry. Include this from the game.
// Returned C strings stay valid for the last eight calls on the same thread, and are cleared by Shutdown.
#pragma once

#include "blazium_api_common.h"
#include "iblaziumuser.h"
#include "iblaziumanalytics.h"

#ifndef BLAZIUM_API_EXPORTS
inline EBlaziumAPIInitResult BlaziumAPI_InitEx(BlaziumErrMsg *p_out_err_msg) {
	return BlaziumAPI_InitFlat(p_out_err_msg);
}

inline bool BlaziumAPI_Init() {
	return BlaziumAPI_InitEx(nullptr) == k_EBlaziumAPIInitResult_OK;
}
#endif
