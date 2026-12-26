(function (root) {
	const P = root.BlaziumPortals;
	const state = { shareableUrl: '', loaded: false };
	function finishLoading() {
		if (!state.loaded && root.PokiSDK && root.PokiSDK.gameLoadingFinished) {
			state.loaded = true;
			root.PokiSDK.gameLoadingFinished();
		}
	}
	function finish(kind) {
		P.emitSlot('break_done', kind);
		P.emitResumed();
	}
	P.handlers.poki = {
		gameplayStart: function () {
			finishLoading();
			if (root.PokiSDK && root.PokiSDK.gameplayStart) {
				root.PokiSDK.gameplayStart();
			}
			return '';
		},
		gameplayStop: function () {
			if (root.PokiSDK && root.PokiSDK.gameplayStop) {
				root.PokiSDK.gameplayStop();
			}
			return '';
		},
		commercialBreak: function () {
			if (!root.PokiSDK || !root.PokiSDK.commercialBreak) {
				return '';
			}
			P.emitPaused();
			root.PokiSDK.commercialBreak().then(function () {
				finish('commercial');
			}, function () {
				finish('commercial');
			});
			return '';
		},
		rewardedBreak: function () {
			if (!root.PokiSDK || !root.PokiSDK.rewardedBreak) {
				return '';
			}
			P.emitPaused();
			// Poki answers true only when the player earned the reward.
			root.PokiSDK.rewardedBreak().then(function (success) {
				P.emitResult('rewardedBreak', { rewarded: success === true });
				finish('rewarded');
			}, function () {
				P.emitResult('rewardedBreak', { rewarded: false });
				finish('rewarded');
			});
			return '';
		},
		getShareableUrl: function () {
			if (state.shareableUrl) {
				return state.shareableUrl;
			}
			if (root.PokiSDK && root.PokiSDK.shareableURL) {
				root.PokiSDK.shareableURL({}).then(function (url) {
					state.shareableUrl = String(url || '');
					P.emitResult('shareableUrl', state.shareableUrl);
				});
			}
			return state.shareableUrl;
		},
	};
	P.reportProgress = function (current, total) {
		if (total > 0 && current >= total) {
			finishLoading();
		}
	};
	P.boot = function () {
		if (!root.PokiSDK || typeof root.PokiSDK.init !== 'function') {
			return Promise.reject(new Error('Poki SDK missing'));
		}
		const host = root.location && root.location.hostname;
		if ((host === 'localhost' || host === '127.0.0.1') && typeof root.PokiSDK.setDebug === 'function') {
			root.PokiSDK.setDebug(true);
		}
		return root.PokiSDK.init().then(function () {
			P._ready = true;
		});
	};
})(globalThis);
