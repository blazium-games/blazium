// Gives the engine the sound of the platform.
//
// The engine plays sound through the web audio interface of a browser. The three platforms have
// the same interface under another name, and without the parts that need a separate thread. The
// engine then mixes the sound in the same thread as the game.
(function (root) {
	const CREATORS = {
		wechat: ["createWebAudioContext"],
		douyin: ["getAudioContext", "createWebAudioContext"],
		tiktok: ["createWebAudioContext"],
	};
	const NODES = ["createGain", "createBufferSource", "createChannelSplitter", "createChannelMerger", "createScriptProcessor"];

	function override(target, name, value) {
		try {
			Object.defineProperty(target, name, { value: value, writable: true, configurable: true });
		} catch (err) {
			// The value of the platform stays.
		}
	}
	// A browser returns the target of connect(), and the engine writes a.connect(b).connect(c).
	function repairNode(node) {
		const connect = node.connect;
		override(node, "connect", function (target) {
			connect.apply(node, arguments);
			return target;
		});
		// The documents of the platforms name only "onended" for the end of a sound.
		if (typeof node.addEventListener !== "function") {
			override(node, "addEventListener", function (name, callback) {
				node[`on${name}`] = callback;
			});
			override(node, "removeEventListener", function (name, callback) {
				if (node[`on${name}`] === callback) {
					node[`on${name}`] = null;
				}
			});
		}
		return node;
	}
	function repairBuffer(buffer) {
		if (typeof buffer.copyToChannel !== "function") {
			override(buffer, "copyToChannel", function (source, channel, start) {
				buffer.getChannelData(channel).set(source, start || 0);
			});
		}
		return buffer;
	}
	function repair(context) {
		NODES.forEach(function (name) {
			const create = context[name];
			if (typeof create === "function") {
				override(context, name, function () {
					return repairNode(create.apply(context, arguments));
				});
			}
		});
		const createBuffer = context.createBuffer;
		override(context, "createBuffer", function () {
			return repairBuffer(createBuffer.apply(context, arguments));
		});
		// The files for a separate sound thread are not in the package.
		if (context.audioWorklet) {
			override(context, "audioWorklet", undefined);
		}
		if (!context.destination.channelCount) {
			override(context.destination, "channelCount", 2);
		}
		if (!context.sampleRate) {
			override(context, "sampleRate", 44100);
		}
	}

	const audio = {
		context: null,
		_stopped: {},

		// Without a sound context the engine uses its silent driver, and the game still runs.
		install: async function (api, provider) {
			const creator = (CREATORS[provider] || []).find(function (name) {
				return typeof api[name] === "function";
			});
			if (!creator) {
				return false;
			}
			try {
				const context = await api[creator]();
				if (!context || typeof context.createScriptProcessor !== "function") {
					return false;
				}
				repair(context);
				audio.context = context;
			} catch (err) {
				console.warn("This platform gave no sound.", err);
				return false;
			}
			// The platforms allow only a few contexts, so every request gets the same one.
			root.AudioContext = function AudioContext() {
				return audio.context;
			};
			audio._listen(api, "onHide", "onShow", "background");
			audio._listen(api, "onAudioInterruptionBegin", "onAudioInterruptionEnd", "interruption");
			return true;
		},
		_listen: function (api, begin, end, reason) {
			if (typeof api[begin] !== "function" || typeof api[end] !== "function") {
				return;
			}
			api[begin](function () {
				audio._stopped[reason] = true;
				audio._call("suspend");
			});
			api[end](function () {
				delete audio._stopped[reason];
				if (Object.keys(audio._stopped).length === 0) {
					audio._call("resume");
				}
			});
		},
		_call: function (method) {
			const context = audio.context;
			if (!context || typeof context[method] !== "function") {
				return;
			}
			try {
				Promise.resolve(context[method]()).catch(function () {
					// The engine asks again at the next touch.
				});
			} catch (err) {
				// The engine closed the context.
			}
		},
	};
	root.BlaziumHostAudio = audio;
})(typeof globalThis !== "undefined" ? globalThis : this);
