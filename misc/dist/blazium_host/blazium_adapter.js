// The mini-game platforms run a game without a web page. The engine is written for one, so this
// file provides the parts that the engine uses and connects them to the platform.
(function (root) {
	function noop() {}
	function define(name, value) {
		try {
			root[name] = value;
		} catch (err) {
			// Read-only on this platform.
		}
		if (root[name] !== value) {
			try {
				Object.defineProperty(root, name, { value: value, writable: true, configurable: true });
			} catch (err) {
				// The value of the platform stays.
			}
		}
	}
	function defineMissing(name, value) {
		if (typeof root[name] === "undefined" || root[name] === null) {
			define(name, value);
		}
	}
	// Adds the event functions of a web page to an object.
	function makeTarget(target) {
		const listeners = {};
		target.addEventListener = function (type, listener) {
			if (!listeners[type]) {
				listeners[type] = [];
			}
			if (listeners[type].indexOf(listener) < 0) {
				listeners[type].push(listener);
			}
		};
		target.removeEventListener = function (type, listener) {
			listeners[type] = (listeners[type] || []).filter(function (item) {
				return item !== listener;
			});
		};
		target.dispatchEvent = function (event) {
			(listeners[event.type] || []).slice().forEach(function (listener) {
				listener.call(target, event);
			});
			return true;
		};
		return target;
	}
	function element() {
		return makeTarget({
			style: {},
			value: "",
			textContent: "",
			parentElement: null,
			getBoundingClientRect: function () {
				return { x: 0, y: 0, left: 0, top: 0, right: 0, bottom: 0, width: 0, height: 0 };
			},
			appendChild: noop,
			removeChild: noop,
			insertAdjacentElement: noop,
			remove: noop,
			setAttribute: noop,
			removeAttribute: noop,
			focus: noop,
			blur: noop,
			click: noop,
		});
	}

	let canvas = null;
	const page = makeTarget({
		getElementById: function (id) {
			return id === "canvas" ? canvas : null;
		},
		getElementsByTagName: function (tag) {
			return tag === "canvas" && canvas ? [canvas] : [];
		},
		querySelector: function (selector) {
			return selector === "#canvas" || selector === "canvas" ? canvas : null;
		},
		querySelectorAll: function (selector) {
			const found = page.querySelector(selector);
			return found ? [found] : [];
		},
		// The engine creates a second canvas only to ask for WebGL 2. The platforms may not offer
		// WebGL 2 for a second canvas, so the answer comes from the screen.
		createElement: function (tag) {
			return tag === "canvas" && canvas ? canvas : element();
		},
		createElementNS: element,
		createTextNode: function () {
			return {};
		},
		hasFocus: function () {
			return !page.hidden;
		},
		body: element(),
		head: element(),
		documentElement: element(),
		activeElement: null,
		hidden: false,
		visibilityState: "visible",
		title: "",
	});

	function readWindow(api) {
		let info = null;
		["getWindowInfo", "getSystemInfoSync"].forEach(function (method) {
			if (!info && typeof api[method] === "function") {
				info = api[method]();
			}
		});
		info = info || {};
		const width = info.windowWidth || info.screenWidth || canvas.width;
		const height = info.windowHeight || info.screenHeight || canvas.height;
		define("innerWidth", width);
		define("innerHeight", height);
		define("devicePixelRatio", info.pixelRatio || 1);
		define("screen", { width: info.screenWidth || width, height: info.screenHeight || height });
	}

	function prepareCanvas() {
		const getContext = canvas.getContext;
		const contexts = {};
		canvas.id = "canvas";
		canvas.tabIndex = 0;
		canvas.style = {};
		canvas.parentElement = page.body;
		canvas.parentNode = page.body;
		canvas.insertAdjacentElement = noop;
		canvas.focus = function () {
			page.activeElement = canvas;
		};
		canvas.getBoundingClientRect = function () {
			return { x: 0, y: 0, left: 0, top: 0, right: root.innerWidth, bottom: root.innerHeight, width: root.innerWidth, height: root.innerHeight };
		};
		// The first call decides how the picture is drawn. The engine first only asks if WebGL 2
		// exists, without options, so that call gets the options of the real one.
		canvas.getContext = function (type, options) {
			if (!contexts[type]) {
				contexts[type] = getContext.call(canvas, type, options || { alpha: false, antialias: false });
			}
			return contexts[type];
		};
		makeTarget(canvas);
		// "canvas instanceof HTMLCanvasElement" is how the engine recognizes its canvas.
		const type = function HTMLCanvasElement() {};
		Object.defineProperty(type, Symbol.hasInstance, {
			value: function (value) {
				return value === canvas;
			},
		});
		define("HTMLCanvasElement", type);
	}

	function connectTouch(api) {
		const events = { onTouchStart: "touchstart", onTouchMove: "touchmove", onTouchEnd: "touchend", onTouchCancel: "touchcancel" };
		Object.keys(events).forEach(function (method) {
			if (typeof api[method] !== "function") {
				return;
			}
			api[method](function (event) {
				canvas.dispatchEvent({
					type: events[method],
					target: canvas,
					touches: event.touches || [],
					changedTouches: event.changedTouches || [],
					cancelable: false,
					preventDefault: noop,
					stopPropagation: noop,
				});
			});
		});
		// The engine asks for this name to find out if the device has a touch screen.
		define("ontouchstart", null);
	}

	function connectVisibility(api) {
		function change(hidden) {
			page.hidden = hidden;
			page.visibilityState = hidden ? "hidden" : "visible";
			page.dispatchEvent({ type: "visibilitychange", target: page });
		}
		if (typeof api.onShow === "function") {
			api.onShow(change.bind(null, false));
		}
		if (typeof api.onHide === "function") {
			api.onHide(change.bind(null, true));
		}
		if (typeof api.onWindowResize === "function") {
			api.onWindowResize(readWindow.bind(null, api));
		}
	}

	// The platforms have no "crypto". Their own random numbers arrive later, so some are stored.
	function prepareRandom(api) {
		if (root.crypto && typeof root.crypto.getRandomValues === "function") {
			return Promise.resolve();
		}
		const POOL_SIZE = 65536;
		let pool = new Uint8Array(0);
		let asking = null;
		let warned = false;
		function refill() {
			if (typeof api.getRandomValues !== "function") {
				return Promise.resolve();
			}
			if (!asking) {
				asking = new Promise(function (resolve) {
					function done(res) {
						if (res && res.randomValues) {
							pool = new Uint8Array(res.randomValues);
						}
						asking = null;
						resolve();
					}
					api.getRandomValues({ length: POOL_SIZE, success: done, fail: function () {
						done(null);
					} });
				});
			}
			return asking;
		}
		define("crypto", {
			getRandomValues: function (view) {
				const bytes = new Uint8Array(view.buffer, view.byteOffset, view.byteLength);
				const stored = Math.min(bytes.length, pool.length);
				bytes.set(pool.subarray(0, stored));
				pool = pool.subarray(stored);
				if (stored < bytes.length && !warned) {
					warned = true;
					console.warn("This platform gave no secure random numbers. Do not use Crypto for secrets here.");
				}
				for (let i = stored; i < bytes.length; i++) {
					bytes[i] = Math.floor(Math.random() * 256);
				}
				if (pool.length < POOL_SIZE / 2) {
					refill();
				}
				return view;
			},
		});
		return refill();
	}

	define("window", root);
	define("document", page);
	if (typeof root.addEventListener !== "function") {
		makeTarget(root);
	}
	if (typeof root.requestAnimationFrame !== "function") {
		define("requestAnimationFrame", function (callback) {
			return setTimeout(function () {
				callback(Date.now());
			}, 16);
		});
		define("cancelAnimationFrame", function (id) {
			clearTimeout(id);
		});
	}
	defineMissing("devicePixelRatio", 1);
	defineMissing("navigator", { userAgent: "BlaziumHost", language: "en", languages: ["en"] });
	defineMissing("location", { href: "", hostname: "", protocol: "https:", search: "" });
	defineMissing("performance", {
		now: function () {
			return Date.now();
		},
	});
	defineMissing("alert", function (message) {
		console.error(message);
	});
	// Only used for the icons of a browser tab and of the mouse pointer. A mini game has neither.
	defineMissing("Blob", function () {});
	const address = function () {
		throw new TypeError("URL is not available on this platform.");
	};
	address.createObjectURL = function () {
		return "";
	};
	address.revokeObjectURL = noop;
	defineMissing("URL", address);
	if (typeof root.btoa !== "function") {
		root.btoa = function (value) {
			const chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
			let output = "";
			for (let i = 0; i < value.length; i += 3) {
				const a = value.charCodeAt(i);
				const b = i + 1 < value.length ? value.charCodeAt(i + 1) : 0;
				const c = i + 2 < value.length ? value.charCodeAt(i + 2) : 0;
				const triple = (a << 16) | (b << 8) | c;
				output += chars[(triple >> 18) & 63];
				output += chars[(triple >> 12) & 63];
				output += i + 1 < value.length ? chars[(triple >> 6) & 63] : "=";
				output += i + 2 < value.length ? chars[triple & 63] : "=";
			}
			return output;
		};
	}
	if (typeof root.atob !== "function") {
		root.atob = function (value) {
			const chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
			const clean = value.replace(/=+$/, "");
			let output = "";
			for (let i = 0; i < clean.length; i += 4) {
				const a = chars.indexOf(clean[i]);
				const b = chars.indexOf(clean[i + 1]);
				const c = chars.indexOf(clean[i + 2]);
				const d = chars.indexOf(clean[i + 3]);
				const triple = (a << 18) | (b << 12) | ((c & 63) << 6) | (d & 63);
				output += String.fromCharCode((triple >> 16) & 255);
				if (clean[i + 2]) {
					output += String.fromCharCode((triple >> 8) & 255);
				}
				if (clean[i + 3]) {
					output += String.fromCharCode(triple & 255);
				}
			}
			return output;
		};
	}
	defineMissing("Response", function (body) {
		this.body = body;
		this.ok = true;
		this.status = 200;
		this.clone = function () {
			return this;
		};
		this.arrayBuffer = function () {
			return Promise.resolve(body && body.buffer ? body.buffer : body);
		};
	});

	root.BlaziumHostAdapter = {
		installed: true,
		// Connects the page to the platform. Has to run before the engine script is loaded.
		install: function (api) {
			if (typeof api.createCanvas !== "function") {
				return Promise.reject(new Error("The platform gives no canvas."));
			}
			// The first canvas that a game asks for is the screen.
			canvas = api.createCanvas();
			prepareCanvas();
			readWindow(api);
			connectTouch(api);
			connectVisibility(api);
			return prepareRandom(api);
		},
	};
})(typeof globalThis !== "undefined" ? globalThis : this);
