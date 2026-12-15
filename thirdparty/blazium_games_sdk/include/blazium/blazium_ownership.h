// blazium_ownership.h — verify edition and DLC ownership with the game server key.
#pragma once

#include "blazium_api_common.h"

// Ownership is the signed statement, not the client JSON. sig is lowercase hex
// HMAC-SHA256 of statement under the game server key, not an internal platform secret.
// Statement lines: user, game, sku, owned, exp, edition, owns_edition, listing, listing_owned.
// owns_edition and listing_owned are "1" or "0".
// Read owned, edition, owns_edition, listing and listing_owned from BlaziumOwnership
// after verify returns 1. Do not read those fields from the client JSON.

struct BlaziumOwnership {
	int owned;
	int owns_edition;
	int listing_owned;
	int64_t exp;
	char user[128];
	char game[128];
	char sku[128];
	char edition[128];
	char listing[128];
};

// 1 when user_id and game_uid match the statement, now_unix is before exp, and
// the signature matches. A duplicate key or a nested decoy does not decide
// owns_edition. out may be null; on success it receives the statement fields.
S_API int S_CALLTYPE blazium_ownership_verify(const char *ownership_json, const char *game_server_key, const char *user_id, const char *game_uid, int64_t now_unix, BlaziumOwnership *out);

// Writes 64 hex characters and a NUL. out_hex_len must be at least 65. Returns 1 on success.
S_API int S_CALLTYPE blazium_ownership_sign(const char *statement, const char *game_server_key, char *out_hex, int out_hex_len);
