(function (root) {
	const P = root.BlaziumPortals;
	const state = { language: '', firstFrame: false, ready: false };
	function api() {
		return root.ytgame || null;
	}
	function reportError(method, promise) {
		if (promise && promise.then) {
			promise.then(null, function (err) {
				P.emitResult(method, { error: err && err.message ? err.message : String(err) });
			});
		}
	}
	// YouTube takes no file over 30 MiB, so the export packs the WebAssembly file and it is unpacked here.
	const load = root.fetch;
	root.fetch = function (url, options) {
		if (typeof url !== 'string' || !url.endsWith('.wasm')) {
			return load.call(root, url, options);
		}
		return load.call(root, `${url}.bin`, options).then(function (response) {
			if (!response.ok) {
				return load.call(root, url, options);
			}
			// Unpacked in one piece: the browser compiles many small pieces much slower.
			return new Response(response.body.pipeThrough(new DecompressionStream('gzip'))).arrayBuffer();
		}).then(function (result) {
			return result instanceof ArrayBuffer ? new Response(result, { headers: { 'content-type': 'application/wasm' } }) : result;
		});
	};
	P.handlers.youtube = {
		firstFrame: function () {
			const game = api();
			if (!state.firstFrame && game && game.game && game.game.firstFrameReady) {
				state.firstFrame = true;
				game.game.firstFrameReady();
			}
			return '';
		},
		gameReady: function () {
			const game = api();
			// YouTube wants the first frame before this. The page calls it when the game has started.
			P.handlers.youtube.firstFrame();
			if (!state.ready && game && game.game && game.game.gameReady) {
				state.ready = true;
				game.game.gameReady();
			}
			return '';
		},
		sendScore: function (args) {
			const game = api();
			if (game && game.engagement && game.engagement.sendScore) {
				reportError('sendScore', game.engagement.sendScore({ value: Number(args.score || 0) }));
			}
			return '';
		},
		saveData: function (args) {
			const game = api();
			if (game && game.game && game.game.saveData) {
				reportError('saveData', game.game.saveData(String(args.data || '')));
			}
			return '';
		},
		loadData: function () {
			const game = api();
			if (game && game.game && game.game.loadData) {
				const loading = game.game.loadData();
				// An empty text means a new player, so a failed load must not look like one.
				reportError('loadData', loading);
				loading.then(function (data) {
					P.emitResult('loadData', data || '');
				}, function () {});
			}
			return '';
		},
		getLanguage: function () {
			return state.language;
		},
		isAudioEnabled: function () {
			const game = api();
			if (game && game.system && typeof game.system.isAudioEnabled === 'function') {
				return game.system.isAudioEnabled() ? 'true' : 'false';
			}
			return 'true';
		},
	};
	root.YoutubePlayables ||= {};
	root.YoutubePlayables.gameReady = function () {
		P.handlers.youtube.gameReady();
	};
	const game = api();
	if (game && game.system) {
		if (typeof game.system.getLanguage === 'function') {
			Promise.resolve(game.system.getLanguage()).then(function (language) {
				state.language = String(language || '');
			}, function () {});
		}
		if (typeof game.system.onAudioEnabledChange === 'function') {
			game.system.onAudioEnabledChange(function (enabled) {
				P.emitSlot('audio', enabled === true);
			});
		}
		if (typeof game.system.onPause === 'function') {
			game.system.onPause(function () {
				P.emitPaused();
			});
		}
		if (typeof game.system.onResume === 'function') {
			game.system.onResume(function () {
				P.emitResumed();
			});
		}
	}
	P._ready = !!game;
})(globalThis);
