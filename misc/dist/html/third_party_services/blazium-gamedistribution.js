(function (root) {
	const P = root.BlaziumPortals;
	const config = P.config();
	const state = { kind: '', stopped: false, rewarded: false, timer: 0 };
	function resume() {
		if (state.stopped) {
			state.stopped = false;
			P.emitResumed();
		}
	}
	function finish(answer) {
		const kind = state.kind;
		clearTimeout(state.timer);
		state.kind = '';
		resume();
		if (kind) {
			P.emitResult(kind, answer);
		}
	}
	// The SDK does not always say that no ad came.
	function finishLater(milliseconds, answer) {
		clearTimeout(state.timer);
		state.timer = setTimeout(finish, milliseconds, answer);
	}
	root.GD_OPTIONS = {
		gameId: config.gameId || '',
		onEvent: function (event) {
			const name = event && event.name ? event.name : '';
			if (name === 'SDK_GAME_PAUSE') {
				clearTimeout(state.timer);
				if (!state.stopped) {
					state.stopped = true;
					P.emitPaused();
				}
			} else if (name === 'SDK_GAME_START') {
				if (state.stopped) {
					resume();
					// The event for the reward can come after this one.
					finishLater(500, 'closed');
				}
			} else if (name === 'SDK_REWARDED_WATCH_COMPLETE') {
				if (state.kind === 'rewarded' && !state.rewarded) {
					state.rewarded = true;
					P.emitResult('rewarded', 'rewarded');
				}
			}
		},
	};
	function show(kind, type) {
		if (state.kind) {
			return ''; // An ad is already on its way. It gives the answer.
		}
		state.kind = kind;
		state.rewarded = false;
		if (!root.gdsdk || typeof root.gdsdk.showAd !== 'function') {
			finishLater(0, 'failed'); // Not at once, so that the game can wait for it.
			return '';
		}
		finishLater(30000, 'failed');
		try {
			const shown = type ? root.gdsdk.showAd(type) : root.gdsdk.showAd();
			if (shown && typeof shown.then === 'function') {
				shown.then(function () {
					if (state.kind && !state.stopped) {
						finishLater(1000, 'closed');
					}
				}, function () {
					finish('failed');
				});
			}
		} catch (err) {
			finishLater(0, 'failed');
		}
		return '';
	}
	P.handlers.gamedistribution = {
		showAd: function () {
			return show('ad', '');
		},
		showRewarded: function () {
			return show('rewarded', 'rewarded');
		},
	};
	P._ready = true;
})(globalThis);
