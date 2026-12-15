-- Source: blazium-games/games_sapi@e2587097cbb912739e43e2ff1bf6aafe6a03856e
-- Type definitions for games_sapi logic packs. Point luau-lsp at this file:
--   "luau-lsp.types.definitionFiles": ["types/sapi.d.luau"]

export type SapiError = { ok: boolean, code: string, message: string, scope: string? }

export type SapiUser = { id: string, username: string, avatar_url: string, owns_game: boolean, guest: boolean? }

export type SapiRequest = {
	method: string,
	logic: string,
	action: string, -- sub-path after the logic: "claim", "custom/craft", or "" on a bare route; api.call("logic/action") sets it with method "CALL"
	game: string,
	channel: string,
	request_id: string,
	ip: string,
	caller: "anonymous" | "user" | "guest" | "service" | "signed" | "schedule" | "admin" | "test" | "platform",
	plan: "free" | "premium" | "business",
	query: { [string]: string },
	-- Includes x-payment-verified, x-payment-price-cents, x-payment-protocol, x-payment-method, x-payment-ref, and x-payment-channel on paid HTTP routes.
	headers: { [string]: string },
	raw: string,
	body: any,
	user: SapiUser?,
}

export type SapiResponse = { status: number, headers: { [string]: string }?, body: any }

export type PaymentSpec = {
	price_cents: number, -- 1 to 50000 ($0.01 to $500.00)
	mode: ("402" | "channel")?, -- "402" (default, accepts MPP / x402 / Payment Channels) or "channel" (Payment Channels only)
}

export type SetOptions = { ttl: number?, sync: boolean? }
export type ListOptions = { prefix: string?, after: string?, limit: number? }
export type ListRow = { key: string, value: any }

export type DataScope = {
	get: (self: DataScope, key: string) -> any,
	get_versioned: (self: DataScope, key: string) -> (any, number),
	get_many: (self: DataScope, keys: { string }) -> { [string]: any },
	set: (self: DataScope, key: string, value: any, options: SetOptions?) -> (),
	delete: (self: DataScope, key: string, options: SetOptions?) -> (),
	incr: (self: DataScope, key: string, delta: number?, options: SetOptions?) -> number,
	cas: (self: DataScope, key: string, version: number, value: any, options: SetOptions?) -> boolean,
	list: (self: DataScope, options: ListOptions?) -> ({ ListRow }, string?),
}

export type CallableScope = DataScope & ((self: any, id: string?) -> DataScope)

export type BoardEntry = { rank: number, user: string, score: number }

export type Board = {
	submit: (self: Board, score: number, options: { user: string?, mode: ("best" | "lowest" | "latest" | "sum")? }?) -> (),
	top: (self: Board, n: number?, options: { offset: number?, ascending: boolean? }?) -> { BoardEntry },
	rank: (self: Board, user: string?, options: { ascending: boolean? }?) -> (number?, number?), -- (rank, score), nil when the player has no score
	around: (self: Board, user: string?, n: number?) -> { BoardEntry },
	count: (self: Board) -> number,
	reset: (self: Board) -> (),
}

export type HttpRequest = { url: string, method: string?, headers: { [string]: string }?, body: any, timeout_ms: number? }
export type HttpResponse = { ok: boolean, status: number, body: string, headers: { [string]: string }, json: any, error: string? }

export type Rng = {
	int: (self: Rng, lo: number, hi: number) -> number,
	float: (self: Rng) -> number,
	pick: <T>(self: Rng, list: { T }) -> T,
	shuffle: <T>(self: Rng, list: { T }) -> { T },
}

export type Schema = {
	type: ("any" | "string" | "number" | "integer" | "boolean" | "table" | "object" | "array")?,
	optional: boolean?,
	enum: { any }?,
	min: number?,
	max: number?,
	min_len: number?,
	max_len: number?,
	items: Schema?,
	fields: { [string]: Schema }?,
	extra: boolean?,
}

declare data: {
	global: DataScope,
	channel: CallableScope,
	user: CallableScope,
}

declare function board(name: string, options: { channel: string? }?): Board

declare secrets: { get: (name: string) -> string? }
declare config: { get: (name: string, default: any?) -> any }

declare progress: {
	unlock: (slug: string, options: { user: string? }?) -> (),
	stat: (slug: string, value: number, options: { user: string?, mode: ("set" | "add" | "max" | "min")? }?) -> (),
	event: (name: string, fields: { [string]: any }?, options: { user: string? }?) -> (),
}

declare items: {
	grant: (item: string, quantity: number?, options: { user: string? }?) -> (),
	list: (options: { user: string? }?) -> { any },
}

declare webhook: {
	send: (url: string, body: any, options: { secret: string?, headers: { [string]: string }? }?) -> (),
}

export type LobbySummary = {
	id: string,
	name: string,
	type: string,
	host: string,
	players: number,
	max_players: number,
	sealed: boolean,
	state: string,
	created_ms: number,
}

-- Needs "lobby" in uses. Each call asks games_slobby and waits, so keep them few. A failure raises {ok, code, message}.
declare lobby: {
	list: () -> { LobbySummary },
	get: (lobby_id: string) -> LobbySummary & { peers: { string }, public_data: { [string]: any }, tags: { [string]: any } },
	-- Players see the event as "sapi.<event>".
	broadcast: (lobby_id: string, event: string, data: any?) -> { players: number },
	send_user: (user_id: string, event: string, data: any?) -> { lobby_id: string },
	kick: (lobby_id: string, user_id: string, options: { ban_seconds: number? }?) -> boolean,
	-- A nil value removes the key. Public data holds at most 32 keys of 2 KiB.
	set_data: (lobby_id: string, key: string, value: any?) -> boolean,
	-- Runs the handler the lobby script registered with lobby.rpc.register(name, fn) and returns what it returned.
	call: (lobby_id: string, name: string, body: any?) -> any,
}

declare log: {
	debug: (message: string, fields: { [string]: any }?) -> (),
	info: (message: string, fields: { [string]: any }?) -> (),
	warn: (message: string, fields: { [string]: any }?) -> (),
	error: (message: string, fields: { [string]: any }?) -> (),
}

declare api: {
	http: (request: string | HttpRequest) -> HttpResponse,
	call: (target: string, body: any?, options: { method: string?, query: { [string]: string }? }?) -> any, -- target is "logic" or "logic/action"
	json: { encode: (value: any) -> string, decode: (text: string) -> any },
	game: string,
	channel: string,
	plan: string,
	request_id: string,
}

declare std: {
	time: {
		now: () -> number,
		now_ms: () -> number,
		date: (t: number?) -> { year: number, month: number, day: number, hour: number, min: number, sec: number, wday: number, yday: number },
		iso: (t: number?) -> string,
		start_of_day: (t: number?) -> number,
		start_of_week: (t: number?) -> number,
		start_of_month: (t: number?) -> number,
		add_days: (t: number, days: number) -> number,
	},
	crypto: {
		sha256: (text: string) -> string,
		hmac_sha256: (key: string, text: string) -> string,
		uuid: () -> string,
		random_hex: (bytes: number?) -> string,
		equal: (a: string, b: string) -> boolean,
		base64_encode: (text: string) -> string,
		base64_decode: (text: string) -> string?,
	},
	random: {
		new: (seed: number) -> Rng,
		int: (lo: number, hi: number) -> number,
		float: () -> number,
	},
	validate: (value: any, schema: Schema) -> (boolean, string?),
	ratelimit: (key: string, limit: number, window_sec: number) -> boolean,
	json: { encode: (value: any) -> string, decode: (text: string) -> any },
}

-- Only inside *.test.luau files.
declare t: {
	call: (target: string, options: { user: string?, service: boolean?, method: string?, body: any?, query: { [string]: string }? }?) -> { status: number, body: any, headers: { [string]: string }, error: string? },
	clock: { set: (unix_sec: number) -> (), advance: (sec: number) -> (), now: () -> number },
	eq: (actual: any, expected: any, message: string?) -> (),
	ok: (value: any, message: string?) -> (),
}
