(function (root) {
	const P = root.BlaziumPortals;
	const state = { ad: false, held: false, stopped: false };
	function sdk() {
		return P._ready && root.bridge ? root.bridge : null;
	}
	function quiet(result) {
		if (result && typeof result.catch === 'function') {
			result.catch(function () {});
		}
		return '';
	}
	// An ad and the portal can both stop the game. It goes on when neither does.
	function update() {
		const stopped = state.ad || state.held;
		if (stopped !== state.stopped) {
			state.stopped = stopped;
			if (stopped) {
				P.emitPaused();
			} else {
				P.emitResumed();
			}
		}
	}
	function message(name) {
		const current = sdk();
		return current ? quiet(current.platform.sendMessage(name)) : '';
	}
	function onAd(kind) {
		return function (next) {
			if (next === 'opened') {
				state.ad = true;
			} else if (next === 'closed' || next === 'failed') {
				state.ad = false;
			}
			update();
			if (next === 'closed' || next === 'failed' || next === 'rewarded') {
				P.emitResult(kind, next);
			}
		};
	}
	function showAd(kind, supported, show) {
		const current = sdk();
		if (!current || !current.advertisement[supported]) {
			P.emitResult(kind, 'failed');
			return '';
		}
		current.advertisement[show]();
		return '';
	}
	P.handlers.playgama = {
		gameReady: function () {
			return message('game_ready');
		},
		gameplayStart: function () {
			return message('gameplay_started');
		},
		gameplayStop: function () {
			return message('gameplay_stopped');
		},
		showInterstitial: function () {
			return showAd('interstitial', 'isInterstitialSupported', 'showInterstitial');
		},
		showRewarded: function () {
			return showAd('rewarded', 'isRewardedSupported', 'showRewarded');
		},
		isRewardedSupported: function () {
			const current = sdk();
			return !!current && current.advertisement.isRewardedSupported === true;
		},
		submitScore: function (args) {
			const current = sdk();
			if (!current || current.leaderboards.type === 'not_available') {
				return '';
			}
			return quiet(current.leaderboards.setScore(String(args.board || ''), Number(args.score || 0)));
		},
		saveData: function (args) {
			const current = sdk();
			const key = String(args.key || '');
			function done(ok) {
				P.emitResult('saveData', { key: key, ok: ok });
			}
			if (!current) {
				done(false);
				return '';
			}
			current.storage.set(key, String(args.value || '')).then(function () {
				done(true);
			}, function () {
				done(false);
			});
			return '';
		},
		loadData: function (args) {
			const current = sdk();
			const key = String(args.key || '');
			function done(value) {
				const found = value !== undefined && value !== null;
				P.emitResult('loadData', { key: key, found: found, value: found ? String(value) : '' });
			}
			if (!current) {
				done(null);
				return '';
			}
			current.storage.get(key, false).then(done, function () {
				done(null);
			});
			return '';
		},
		getPlatformId: function () {
			const current = sdk();
			return current ? String(current.platform.id || '') : '';
		},
		getLanguage: function () {
			const current = sdk();
			return current ? String(current.platform.language || '') : '';
		},
	};
	P.reportProgress = function (current, total) {
		if (sdk() && total > 0 && typeof root.bridge.setGameLoadingProgress === 'function') {
			root.bridge.setGameLoadingProgress(Math.min(100, Math.round((current / total) * 100)));
		}
	};
	// The game also starts when the SDK is blocked, fails or does not answer.
	P.boot = function () {
		const current = root.bridge;
		if (!current || typeof current.initialize !== 'function') {
			return Promise.resolve();
		}
		const started = current.initialize().then(function () {
			const events = current.EVENT_NAME;
			current.advertisement.on(events.INTERSTITIAL_STATE_CHANGED, onAd('interstitial'));
			current.advertisement.on(events.REWARDED_STATE_CHANGED, onAd('rewarded'));
			current.platform.on(events.PAUSE_STATE_CHANGED, function (held) {
				state.held = held === true;
				update();
			});
			P._ready = true;
		}).catch(function (err) {
			console.warn('Playgama Bridge did not start.', err); // eslint-disable-line no-console
		});
		const waited = new Promise(function (resolve) {
			setTimeout(resolve, 10000);
		});
		return Promise.race([started, waited]);
	};
})(globalThis);
