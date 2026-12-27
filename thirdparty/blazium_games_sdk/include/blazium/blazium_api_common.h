// blazium_api_common.h — types shared by every Blazium SDK header.
#pragma once

#include <stdint.h>

#define BLAZIUM_SDK_VERSION "2.4.10"
#define BLAZIUM_PIPE_NAME_WIN "\\\\.\\pipe\\blazium"
#define BLAZIUM_PIPE_LEAF "blazium.sock"

typedef char BlaziumErrMsg[1024];

enum EBlaziumAPIInitResult {
	k_EBlaziumAPIInitResult_OK = 0,
	k_EBlaziumAPIInitResult_FailedGeneric = 1,
	k_EBlaziumAPIInitResult_NoHost = 2,
	k_EBlaziumAPIInitResult_VersionMismatch = 3,
	k_EBlaziumAPIInitResult_NoConfig = 4,
	k_EBlaziumAPIInitResult_InvalidConfig = 5,
	k_EBlaziumAPIInitResult_NotLoggedOn = 6,
	k_EBlaziumAPIInitResult_UnknownGame = 7,
	k_EBlaziumAPIInitResult_NotOwned = 8,
};

#if defined(BLAZIUM_API_STATIC)
#define S_API extern "C"
#define S_CALLTYPE
#elif defined(_WIN32)
#if defined(BLAZIUM_API_EXPORTS)
#define S_API extern "C" __declspec(dllexport)
#else
#define S_API extern "C" __declspec(dllimport)
#endif
#define S_CALLTYPE __cdecl
#else
#define S_API extern "C" __attribute__((visibility("default")))
#define S_CALLTYPE
#endif
