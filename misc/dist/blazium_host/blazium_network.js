// Connects the engine's HTTPRequest and WebSocket to the network of the platform.
//
// The platforms only reach servers whose address is registered with them first, and only with
// https:// and wss://. Without that they answer with an error, which the game gets as usual.
(function (root) {
	// The platform has already unpacked and joined the data that these describe.
	const TRANSFER_HEADERS = ["content-encoding", "content-length", "transfer-encoding"];

	// WebSocketPeer needs both for text. The rules are the ones of the web standard.
	function defineText() {
		if (typeof root.TextEncoder === "undefined") {
			root.TextEncoder = function TextEncoder() {};
			root.TextEncoder.prototype.encode = function (value) {
				const bytes = [];
				for (const letter of String(value === undefined ? "" : value)) {
					let code = letter.codePointAt(0);
					if (code >= 0xd800 && code <= 0xdfff) {
						code = 0xfffd;
					}
					if (code < 0x80) {
						bytes.push(code);
					} else if (code < 0x800) {
						bytes.push(0xc0 | (code >> 6), 0x80 | (code & 63));
					} else if (code < 0x10000) {
						bytes.push(0xe0 | (code >> 12), 0x80 | ((code >> 6) & 63), 0x80 | (code & 63));
					} else {
						bytes.push(0xf0 | (code >> 18), 0x80 | ((code >> 12) & 63), 0x80 | ((code >> 6) & 63), 0x80 | (code & 63));
					}
				}
				return new Uint8Array(bytes);
			};
		}
		if (typeof root.TextDecoder === "undefined") {
			root.TextDecoder = function TextDecoder(label, options) {
				const name = String(label || "utf-8").toLowerCase();
				if (["utf-8", "utf8", "utf-16le", "utf-16"].indexOf(name) < 0) {
					throw new RangeError(`The encoding ${label} is not supported.`);
				}
				this.wide = name.indexOf("16") >= 0;
				this.ignoreBOM = !!(options && options.ignoreBOM);
			};
			root.TextDecoder.prototype.decode = function (data) {
				const bytes = toBytes(data);
				const codes = this.wide ? readWide(bytes) : readBytes(bytes);
				let text = "";
				for (let i = !this.ignoreBOM && codes[0] === 0xfeff ? 1 : 0; i < codes.length; i += 4096) {
					text += String.fromCodePoint.apply(null, codes.slice(i, i + 4096));
				}
				return text;
			};
		}
	}
	function readWide(bytes) {
		const codes = [];
		for (let i = 0; i + 1 < bytes.length; i += 2) {
			codes.push(bytes[i] | (bytes[i + 1] << 8));
		}
		return codes;
	}
	function readBytes(bytes) {
		const codes = [];
		let code = 0;
		let needed = 0;
		let lower = 0x80;
		let upper = 0xbf;
		for (let i = 0; i < bytes.length; i++) {
			const byte = bytes[i];
			if (needed > 0) {
				if (byte < lower || byte > upper) {
					// The letter before is not complete. This byte starts a new one.
					codes.push(0xfffd);
					needed = 0;
					i -= 1;
				} else {
					code = (code << 6) | (byte & 63);
					needed -= 1;
					if (needed === 0) {
						codes.push(code);
					}
				}
				lower = 0x80;
				upper = 0xbf;
			} else if (byte < 0x80) {
				codes.push(byte);
			} else if (byte >= 0xc2 && byte <= 0xdf) {
				needed = 1;
				code = byte & 31;
			} else if (byte >= 0xe0 && byte <= 0xef) {
				needed = 2;
				code = byte & 15;
				lower = byte === 0xe0 ? 0xa0 : 0x80;
				upper = byte === 0xed ? 0x9f : 0xbf;
			} else if (byte >= 0xf0 && byte <= 0xf4) {
				needed = 3;
				code = byte & 7;
				lower = byte === 0xf0 ? 0x90 : 0x80;
				upper = byte === 0xf4 ? 0x8f : 0xbf;
			} else {
				codes.push(0xfffd);
			}
		}
		if (needed > 0) {
			codes.push(0xfffd);
		}
		return codes;
	}

	function toBytes(data) {
		if (!data) {
			return new Uint8Array(0);
		}
		return ArrayBuffer.isView(data) ? new Uint8Array(data.buffer, data.byteOffset, data.byteLength) : new Uint8Array(data);
	}
	function toBuffer(data) {
		const bytes = toBytes(data);
		return bytes.buffer.slice(bytes.byteOffset, bytes.byteOffset + bytes.byteLength);
	}
	// The engine always writes the port. WeChat refuses an address with ":443", because the
	// registered address has none.
	function shortAddress(url) {
		return String(url).replace(/^(https|wss)(:\/\/[^/?#]*):443(?=[/?#]|$)/i, "$1$2").replace(/^(http|ws)(:\/\/[^/?#]*):80(?=[/?#]|$)/i, "$1$2");
	}
	function message(err, otherwise) {
		return String((err && (err.errMsg || err.message)) || otherwise);
	}
	// Text is sent as text, because not every platform documents binary data in a request.
	function toData(body) {
		const bytes = toBytes(body);
		const text = new root.TextDecoder("utf-8", { ignoreBOM: true }).decode(bytes);
		const again = new root.TextEncoder().encode(text);
		const same = again.length === bytes.length && again.every(function (value, i) {
			return value === bytes[i];
		});
		return same ? text : toBuffer(bytes);
	}

	function createResponse(result) {
		const headers = [];
		const given = result.header || result.headers || {};
		Object.keys(given).forEach(function (name) {
			if (TRANSFER_HEADERS.indexOf(name.toLowerCase()) < 0) {
				[].concat(given[name]).forEach(function (value) {
					headers.push([name.toLowerCase(), String(value)]);
				});
			}
		});
		let rest = typeof result.data === "string" ? new root.TextEncoder().encode(result.data) : toBytes(result.data);
		const data = rest;
		return {
			ok: result.statusCode >= 200 && result.statusCode < 300,
			status: result.statusCode,
			headers: {
				forEach: function (callback) {
					headers.forEach(function (header) {
						callback(header[1], header[0]);
					});
				},
			},
			body: {
				getReader: function () {
					return {
						read: function () {
							const value = rest;
							rest = null;
							return Promise.resolve(value && value.length ? { value: value, done: false } : { value: undefined, done: true });
						},
					};
				},
			},
			arrayBuffer: function () {
				return Promise.resolve(toBuffer(data));
			},
			abort: function () {},
		};
	}

	function request(api, url, options) {
		return new Promise(function (resolve, reject) {
			const header = {};
			[].concat(options.headers || []).forEach(function (pair) {
				header[pair[0]] = pair[1];
			});
			const call = {
				url: shortAddress(url),
				method: options.method || "GET",
				header: header,
				dataType: "text",
				responseType: "arraybuffer",
				success: function (result) {
					resolve(createResponse(result));
				},
				fail: function (err) {
					reject(new Error(message(err, "The request failed.")));
				},
			};
			if (options.body && options.body.byteLength) {
				call.data = toData(options.body);
			}
			api.request(call);
		});
	}

	function defineSocket(api) {
		const CONNECTING = 0;
		const OPEN = 1;
		const CLOSING = 2;
		const CLOSED = 3;
		function Socket(url, protocols) {
			const socket = this;
			const wanted = [].concat(protocols || []);
			socket.url = shortAddress(url);
			socket.protocol = "";
			socket.readyState = CONNECTING;
			socket.bufferedAmount = 0;
			socket.binaryType = "arraybuffer";
			socket.onopen = null;
			socket.onmessage = null;
			socket.onerror = null;
			socket.onclose = null;

			function emit(name, event) {
				if (socket[name]) {
					socket[name](Object.assign({ type: name.slice(2), target: socket }, event));
				}
			}
			function finish(code, reason) {
				if (socket.readyState !== CLOSED) {
					socket.readyState = CLOSED;
					emit("onclose", { code: code, reason: reason, wasClean: code !== 1006 });
				}
			}
			// A browser always reports the end after an error.
			function failed(err) {
				if (socket.readyState === CLOSED) {
					return;
				}
				console.error(message(err, "The connection failed."));
				emit("onerror", {});
				if (socket.readyState === OPEN) {
					setTimeout(finish, 1000, 1006, "");
				} else {
					finish(1006, "");
				}
			}
			const call = { url: socket.url, fail: function (err) {
				// Not before the engine has set its callbacks.
				setTimeout(failed, 0, err);
			} };
			if (wanted.length) {
				call.protocols = wanted;
			}
			const task = api.connectSocket(call);
			if (!task) {
				throw new Error("The platform gave no connection.");
			}
			task.onOpen(function (result) {
				const header = result && result.header;
				const name = Object.keys(header || {}).find(function (key) {
					return key.toLowerCase() === "sec-websocket-protocol";
				});
				if (name) {
					socket.protocol = String(header[name]);
				} else if (!header && wanted.length === 1) {
					socket.protocol = wanted[0];
				}
				if (socket.readyState === CONNECTING) {
					socket.readyState = OPEN;
					emit("onopen", {});
				}
			});
			task.onMessage(function (result) {
				const data = result.data;
				emit("onmessage", { data: typeof data === "string" ? data : toBuffer(data) });
			});
			task.onError(failed);
			task.onClose(function (result) {
				const code = result && result.code;
				finish(code === undefined ? 1006 : code, String((result && result.reason) || ""));
			});

			socket.send = function (data) {
				const isText = typeof data === "string";
				const size = isText ? data.length : data.byteLength;
				socket.bufferedAmount += size;
				task.send({
					data: isText ? data : toBuffer(data),
					complete: function () {
						socket.bufferedAmount -= size;
					},
				});
			};
			socket.close = function (code, reason) {
				if (socket.readyState >= CLOSING) {
					return;
				}
				socket.readyState = CLOSING;
				const options = { code: code === undefined ? 1000 : code, fail: function () {
					finish(1006, "");
				} };
				if (reason) {
					options.reason = reason;
				}
				task.close(options);
			};
		}
		[Socket, Socket.prototype].forEach(function (target) {
			Object.assign(target, { CONNECTING: CONNECTING, OPEN: OPEN, CLOSING: CLOSING, CLOSED: CLOSED });
		});
		root.WebSocket = Socket;
	}

	defineText();
	root.BlaziumHostNetwork = {
		// Has to run after the file functions, because it passes other addresses on to them.
		install: function (api) {
			const readFile = root.fetch;
			if (typeof api.request === "function") {
				root.fetch = function (url, options) {
					return /^https?:\/\//i.test(String(url)) ? request(api, url, options || {}) : readFile(url, options);
				};
			}
			if (typeof api.connectSocket === "function") {
				defineSocket(api);
			}
		},
	};
})(typeof globalThis !== "undefined" ? globalThis : this);
