import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import vm from "node:vm";
import { fileURLToPath } from "node:url";

const here = path.dirname(fileURLToPath(import.meta.url));
const rootDir = path.resolve(here, "..");

function loadRuntime() {
	const context = vm.createContext({
		console,
		setTimeout,
		clearTimeout,
		Date,
		Promise,
		JSON,
		Uint8Array,
		ArrayBuffer,
		Float32Array,
		btoa: (value) => Buffer.from(value, "binary").toString("base64"),
		atob: (value) => Buffer.from(value, "base64").toString("binary"),
	});
	context.globalThis = context;
	const files = [
		"blazium_adapter.js",
		"blazium_audio.js",
		"blazium_fetch.js",
		"blazium_keyboard.js",
		"blazium_network.js",
		"blazium_storage.js",
		"blazium_runtime.js",
		"blazium_host.js",
		"blazium_loader.js",
	];
	for (const file of files) {
		const source = fs.readFileSync(path.join(rootDir, file), "utf8");
		vm.runInContext(source, context, { filename: file });
	}
	return context;
}

const runtimeFiles = [
	"blazium_adapter.js",
	"blazium_audio.js",
	"blazium_fetch.js",
	"blazium_keyboard.js",
	"blazium_network.js",
	"blazium_storage.js",
	"blazium_runtime.js",
	"blazium_host.js",
	"blazium_loader.js",
	"tiktok_entry.js",
];
for (const file of runtimeFiles) {
	const source = fs.readFileSync(path.join(rootDir, file), "utf8");
	assert.equal(source.includes("eval("), false, `${file} contains eval(`);
}

const tiktokEntry = fs.readFileSync(path.join(rootDir, "tiktok_entry.js"), "utf8");
assert.ok(tiktokEntry.trim().length > 0);
assert.ok(tiktokEntry.includes("/*"));

const ctx = loadRuntime();
assert.equal(ctx.BlaziumHostAdapter.installed, true);
// There is no pretend canvas. The real one comes from the platform.
assert.equal(ctx.document.getElementById("canvas"), null);
// Without a sound context the engine uses its silent driver.
assert.equal(typeof ctx.AudioContext, "undefined");

const handshake = ctx.blaziumHostBridge.handshake();
assert.equal(handshake.abi, 1);
assert.equal(handshake.brand, "blazium-host-bridge");

assert.equal(ctx.BlaziumHostLoader.PATHS.executable, "engine/blazium");
assert.equal(ctx.BlaziumHostLoader.PATHS.wasm, "engine/blazium.wasm.br");
assert.equal(ctx.BlaziumHostLoader.PATHS.pack, "engine/blazium.zip");
assert.equal(ctx.BlaziumHostLoader.PATHS.js, "engine/blazium.js");

ctx.wx = { name: "wx" };
ctx.tt = { name: "tt" };
ctx.TTMinis = { game: { name: "ttminis" } };
assert.equal(ctx.BlaziumHostRuntime.select("tiktok").api.name, "ttminis");
assert.equal(ctx.BlaziumHostRuntime.select("douyin").api.name, "tt");
assert.equal(ctx.BlaziumHostRuntime.select("wechat").api.name, "wx");
assert.equal(ctx.blaziumHostBridge.useProvider("tiktok"), true);
assert.equal(ctx.blaziumHostBridge.provider, "tiktok");
assert.equal(ctx.blaziumHostBridge.api.name, "ttminis");

ctx.WXWebAssembly = {
	instantiate(filePath) {
		assert.equal(typeof filePath, "string");
		assert.equal(filePath, "engine/blazium.wasm.br");
		return Promise.resolve({ instance: { exports: {} }, module: { provider: "wechat" } });
	},
};
ctx.TTWebAssembly = {
	instantiate(filePath) {
		assert.equal(typeof filePath, "string");
		return Promise.resolve({ instance: { exports: {} }, module: { provider: "tt", path: filePath } });
	},
};
ctx.blaziumHostBridge.useProvider("wechat");
const wechatResult = await ctx.BlaziumHostLoader.instantiateWasm({}, () => {});
assert.equal(wechatResult.module.provider, "wechat");
assert.equal(ctx.BlaziumHostLoader.lastCall.provider, "wechat");
assert.equal(ctx.BlaziumHostLoader.lastCall.argument, "path");

ctx.blaziumHostBridge.useProvider("douyin");
const douyinResult = await ctx.BlaziumHostLoader.instantiateWasm({}, () => {});
assert.equal(douyinResult.module.provider, "tt");

ctx.blaziumHostBridge.useProvider("tiktok");
const tiktokResult = await ctx.BlaziumHostLoader.instantiateWasm({}, () => {});
assert.equal(tiktokResult.module.path, "engine/blazium.wasm.br");
assert.equal(ctx.BlaziumHostLoader.compilerFor("tiktok"), ctx.TTWebAssembly);
assert.equal(ctx.BlaziumHostLoader.compilerFor("wechat"), ctx.WXWebAssembly);

const reads = [];
const screen = { width: 1, height: 1, getContext: (type, options) => ({ type, options }) };
let touch = null;
ctx.wx = {
	name: "wx",
	createCanvas() {
		return screen;
	},
	getSystemInfoSync() {
		return { windowWidth: 400, windowHeight: 200, pixelRatio: 2 };
	},
	onTouchStart(callback) {
		touch = callback;
	},
	getFileSystemManager() {
		return {
			readFile(options) {
				reads.push(options.filePath);
				options.success({ data: new Uint8Array([1, 2, 3]) });
			},
			readFileSync() {
				return new Uint8Array([4]);
			},
		};
	},
	loadSubpackage(options) {
		assert.equal(options.name, "engine");
		options.success();
	},
};
ctx.tt = null;
ctx.TTMinis = null;
const preloaded = [];
let startOptions = null;
ctx.BlaziumEngine = function BlaziumEngine(config) {
	this.config = config;
	this.init = async () => {};
	this.preloadFile = async (file, target) => {
		preloaded.push([file, target]);
	};
	this.start = async (options) => {
		startOptions = options;
	};
};
await ctx.BlaziumHostLoader.start({ provider: "wechat" });
assert.equal(ctx.blaziumHostBridge.engine.config.executable, "engine/blazium");
assert.equal(ctx.blaziumHostBridge.engine.config.mainPack, "engine/blazium.zip");
assert.equal(ctx.BlaziumHostFetch.installed, true);
// The engine gets the game, and the canvas of the platform.
assert.deepEqual(preloaded, [["engine/blazium.zip", "engine/blazium.zip"]]);
assert.deepEqual(Array.from(startOptions.args), ["--main-pack", "engine/blazium.zip"]);
assert.equal(ctx.document.getElementById("canvas"), screen);
assert.equal(ctx.document.getElementsByTagName("canvas")[0], screen);
assert.equal(vm.runInContext("document.querySelector('#canvas') instanceof HTMLCanvasElement", ctx), true);
assert.equal(vm.runInContext("({}) instanceof HTMLCanvasElement", ctx), false);
assert.deepEqual([ctx.innerWidth, ctx.innerHeight, ctx.devicePixelRatio], [400, 200, 2]);
assert.equal(screen.getContext("webgl2").options.antialias, false);
const touched = [];
screen.addEventListener("touchstart", (event) => touched.push(event.changedTouches[0].clientX));
touch({ touches: [], changedTouches: [{ identifier: 0, clientX: 12, clientY: 3 }] });
assert.deepEqual(touched, [12]);
const random = ctx.crypto.getRandomValues(new Uint8Array(32));
assert.ok(random.some((value) => value !== 0));

// The platform reads the WebAssembly file itself. Other files come from the package.
assert.equal((await (await ctx.fetch("engine/blazium.wasm")).arrayBuffer()).byteLength, 0);
assert.deepEqual(reads, []);
const response = await ctx.fetch("engine/blazium.zip");
assert.deepEqual(reads, ["engine/blazium.zip"]);
const bytes = new Uint8Array(await response.arrayBuffer());
assert.deepEqual(Array.from(bytes), [1, 2, 3]);

const settle = () => new Promise((resolve) => setTimeout(resolve, 5));
// A rewarded ad. WeChat and Douyin return the same object for the same ad unit.
function makeAd(shows) {
	const close = [];
	return {
		close,
		loads: 0,
		show() {
			return shows.shift() ? Promise.resolve() : Promise.reject(new Error("no ad"));
		},
		load() {
			this.loads++;
			return Promise.resolve();
		},
		onClose(callback) {
			close.push(callback);
		},
		onError() {},
	};
}
async function playAd(provider, ads) {
	const page = loadRuntime();
	const results = [];
	const api = { createRewardedVideoAd: () => ads.length > 1 ? ads.shift() : ads[0] };
	page.wx = provider === "wechat" ? api : null;
	page.TTMinis = provider === "tiktok" ? { game: api } : null;
	page.blaziumHostBridge.useProvider(provider);
	page.blaziumHostBridge.bind("result", (json) => results.push(JSON.parse(json)));
	return { results, show: () => page.blaziumHostBridge.call(provider, "showRewardedAd", '{"adUnitId":"a"}') };
}

const shared = makeAd([true, true]);
const twice = await playAd("wechat", [shared]);
twice.show();
await settle();
twice.show();
await settle();
shared.close.forEach((callback) => callback({ isEnded: true }));
assert.equal(twice.results.length, 1, "one watched ad gives one reward");

const retried = makeAd([false, true]);
const retry = await playAd("wechat", [retried]);
retry.show();
await settle();
assert.equal(retried.loads, 1);
assert.deepEqual(retry.results, []);

const empty = await playAd("wechat", [makeAd([false, false])]);
empty.show();
await settle();
assert.deepEqual(empty.results, [{ method: "rewarded", payload: { isEnded: false, error: "no ad" } }]);

const first = makeAd([true]);
const second = makeAd([true]);
const tiktokAds = await playAd("tiktok", [first, second]);
tiktokAds.show();
tiktokAds.show();
await settle();
assert.equal(first.close.length + second.close.length, 2, "TikTok gets a new ad each time");

for (const [platform, method] of [["android", "requestGamePayment"], ["ios", "openAwemeCustomerService"]]) {
	const page = loadRuntime();
	const results = [];
	const paid = [];
	page.tt = { getSystemInfoSync: () => ({ platform }) };
	page.tt[method] = (options) => {
		paid.push(options.orderAmount);
		options.success();
		options.fail({ errMsg: "cancelled", errCode: -2 });
	};
	page.blaziumHostBridge.useProvider("douyin");
	page.blaziumHostBridge.bind("result", (json) => results.push(JSON.parse(json).payload));
	page.blaziumHostBridge.call("douyin", "requestGamePayment", '{"orderAmount":10}');
	assert.deepEqual(paid, [10]);
	assert.deepEqual(results, [{ ok: true }, { ok: false, error: "cancelled", code: -2 }]);
}

for (const supported of [true, false]) {
	const page = loadRuntime();
	const results = [];
	let reported = 0;
	page.TTMinis = {
		game: {
			canIUse: () => supported,
			getRevisitMissionReward: (options) => options.success({ canReceiveReward: true, rewardScene: "ADD_TO_DESKTOP" }),
			reportMissionRewardGranted: () => reported++,
		},
	};
	page.blaziumHostBridge.useProvider("tiktok");
	page.blaziumHostBridge.bind("result", (json) => results.push(JSON.parse(json).payload));
	page.blaziumHostBridge.call("tiktok", "checkRevisitReward", "");
	page.blaziumHostBridge.call("tiktok", "reportRevisitReward", "");
	assert.deepEqual(results, [{ canReceiveReward: supported, rewardScene: supported ? "ADD_TO_DESKTOP" : "" }]);
	assert.equal(reported, supported ? 1 : 0);
}

// A host runs game.js of the package folder. The exported folder must reach the engine that way,
// so this part uses the file that the exporter writes and no engine from the test itself.
const exporter = fs.readFileSync(path.resolve(rootDir, "../../../platform/web/export/export_platform_host.cpp"), "utf8");
const entryMatch = exporter.match(/root\.path_join\("engine\/game\.js"\), "((?:[^"\\]|\\.)*)"/);
assert.ok(entryMatch, "the exporter writes no engine/game.js");
const packageFiles = {
	"engine/game.js": JSON.parse(`"${entryMatch[1]}"`),
	"engine/blazium.js": `const Engine = function (config) { this.config = config; };
Engine.prototype = { init: async () => {}, preloadFile: async () => {}, start: async () => {}, ensureFSDirectory: () => {}, copyToFS: () => {} };
if (typeof window !== "undefined") { window["BlaziumEngine"] = Engine; }`,
};
const host = loadRuntime();
host.window = host.window || host;
function runPackageFile(name) {
	assert.ok(name in packageFiles, `missing package file ${name}`);
	const wrapped = vm.runInContext(`(function (require) {${packageFiles[name]}\n})`, host, { filename: name });
	wrapped((target) => runPackageFile(path.posix.join(path.posix.dirname(name), target)));
}
host.wx = {
	createCanvas: () => ({ getContext: () => null }),
	getFileSystemManager: ctx.wx.getFileSystemManager,
	loadSubpackage(options) {
		runPackageFile(`${options.name}/game.js`);
		options.success();
	},
};
await host.BlaziumHostLoader.start({ provider: "wechat" });
assert.equal(host.blaziumHostBridge.engine.config.executable, "engine/blazium");

// The username comes from the Devvit Web context, without a message to the parent page.
const reddit = vm.createContext({ addEventListener() {}, devvit: { context: { username: "tester" } } });
reddit.globalThis = reddit;
reddit.BlaziumPortals = { handlers: {} };
vm.runInContext(fs.readFileSync(path.resolve(rootDir, "../html/third_party_services/blazium-reddit.js"), "utf8"), reddit);
assert.equal(reddit.BlaziumPortals.handlers.reddit.getUsername(), "tester");
reddit.devvit = undefined;
assert.equal(reddit.BlaziumPortals.handlers.reddit.getUsername(), "");

// The storage of a platform. WeChat refuses to write an empty file. "limit" counts bytes.
function makeDisk({ limit = Infinity, unlink = true } = {}) {
	const disk = { files: new Map(), writes: [], limit };
	const missing = (file) => new Error(`no such file or directory ${file}`);
	disk.fs = {
		accessSync: (file) => {
			if (!disk.files.has(file)) {
				throw missing(file);
			}
		},
		readFileSync: (file, encoding) => {
			if (!disk.files.has(file)) {
				throw missing(file);
			}
			const data = disk.files.get(file);
			return encoding ? data.toString("utf8") : new Uint8Array(data).buffer;
		},
		writeFileSync: (file, data) => {
			assert.ok(file.startsWith("disk://user/"), `${file} is outside of the folder of the game`);
			const bytes = Buffer.from(data);
			assert.ok(bytes.length > 0, "data to write is empty");
			disk.writes.push(file);
			let size = bytes.length;
			disk.files.forEach((other, name) => {
				size += name === file ? 0 : other.length;
			});
			if (size > disk.limit) {
				throw new Error("the maximum size of the file storage limit is exceeded");
			}
			disk.files.set(file, bytes);
		},
	};
	if (unlink) {
		disk.fs.unlinkSync = (file) => disk.files.delete(file);
	}
	return disk;
}
function openDisk(disk, env = { env: { USER_DATA_PATH: "disk://user" } }) {
	const storage = loadRuntime().BlaziumHostStorage;
	assert.equal(storage.open({ getFileSystemManager: () => disk.fs, ...env }), true);
	return storage;
}
let clock = 0;
const makeTree = (files, folders = []) => ({
	folders,
	files: Object.entries(files).map(([name, text]) => ({ path: name, size: Buffer.byteLength(text), time: ++clock, read: () => new Uint8Array(Buffer.from(text)) })),
});
const loadAll = (storage) => {
	const tree = storage.load();
	return { folders: Array.from(tree.folders), files: Object.fromEntries(Array.from(tree.files, (file) => [file.path, Buffer.from(file.data).toString()])) };
};

for (const unlink of [true, false]) {
	const disk = makeDisk({ unlink });
	let storage = openDisk(disk);
	assert.deepEqual(loadAll(storage), { folders: [], files: {} });
	const tree = makeTree({ "a/save.cfg": "one", "empty.txt": "", "big.bin": "x".repeat(1000) }, ["a", "b"]);
	storage.save(tree);
	assert.deepEqual(loadAll(openDisk(disk)), { folders: ["a", "b"], files: { "a/save.cfg": "one", "empty.txt": "", "big.bin": "x".repeat(1000) } });

	// Nothing is written if nothing changed, also after a restart.
	storage = openDisk(disk);
	storage.load();
	disk.writes.length = 0;
	storage.save(tree);
	assert.deepEqual(disk.writes, []);

	// A changed file is written alone, and a deleted file is gone.
	const [, , big] = tree.files;
	storage.save({ folders: ["a"], files: [makeTree({ "a/save.cfg": "two" }).files[0], big] });
	assert.equal(disk.writes.length, 2, "one file and the index");
	assert.deepEqual(loadAll(openDisk(disk)), { folders: ["a"], files: { "a/save.cfg": "two", "big.bin": "x".repeat(1000) } });

	// Many saves do not fill the storage.
	for (let i = 0; i < 50; i++) {
		storage.save({ folders: [], files: [makeTree({ "a/save.cfg": `number ${i}` }).files[0], big] });
	}
	assert.ok(disk.files.size <= 6, `${disk.files.size} files are left`);
	assert.equal(loadAll(openDisk(disk)).files["a/save.cfg"], "number 49");
}

// The app can be closed at each point of a save. The state before or after it has to be readable.
for (const cut of [0, 1, 2]) {
	for (const unlink of [true, false]) {
		const disk = makeDisk({ unlink });
		const storage = openDisk(disk);
		storage.save(makeTree({ one: "1", two: "1" }));
		storage.save(makeTree({ one: "22", two: "22" }));
		const write = disk.fs.writeFileSync;
		let count = 0;
		disk.fs.writeFileSync = (file, data) => {
			if (count++ === cut) {
				disk.files.set(file, Buffer.from(data).subarray(0, 1));
				throw new Error("closed");
			}
			write(file, data);
		};
		assert.throws(() => storage.save(makeTree({ one: "333", two: "333" })), /closed/);
		disk.fs.writeFileSync = write;
		assert.deepEqual(loadAll(openDisk(disk)).files, { one: "22", two: "22" });
		// The next save of the same run works.
		storage.save(makeTree({ one: "4444", two: "4444" }));
		assert.deepEqual(loadAll(openDisk(disk)).files, { one: "4444", two: "4444" });
	}
}

// A full storage keeps the last save.
{
	const disk = makeDisk({ limit: 2000 });
	const storage = openDisk(disk);
	storage.save(makeTree({ save: "good" }));
	assert.throws(() => storage.save(makeTree({ save: "x".repeat(3000) })), /limit is exceeded/);
	assert.deepEqual(loadAll(openDisk(disk)).files, { save: "good" });
}

// A file that cannot be read once is not forgotten by the next save.
{
	const disk = makeDisk();
	openDisk(disk).save(makeTree({ first: "1", second: "2" }));
	const read = disk.fs.readFileSync;
	disk.fs.readFileSync = (file, encoding) => {
		if (file.endsWith("0.bin")) {
			throw new Error("busy");
		}
		return read(file, encoding);
	};
	const storage = openDisk(disk);
	const error = console.error;
	console.error = () => {};
	assert.deepEqual(loadAll(storage).files, { second: "2" });
	console.error = error;
	storage.save(makeTree({ second: "3" }));
	disk.fs.readFileSync = read;
	assert.deepEqual(loadAll(openDisk(disk)).files, { first: "1", second: "3" });

	// If the index exists and cannot be read, nothing may be overwritten.
	disk.fs.readFileSync = () => {
		throw new Error("busy");
	};
	assert.throws(() => openDisk(disk).load(), /busy/);
}

// Douyin replaces "env" with a call. A platform without a folder has no saves.
assert.equal(openDisk(makeDisk(), { getEnvInfoSync: () => ({ common: { USER_DATA_PATH: "disk://user/" } }) }).ready, true);
assert.equal(loadRuntime().BlaziumHostStorage.open({ getFileSystemManager: () => makeDisk().fs }), false);
assert.equal(loadRuntime().BlaziumHostStorage.open({}), false);

// Going to the background saves, after the game had its chance to write.
{
	const page = loadRuntime();
	const order = [];
	let hide = null;
	page.wx = {
		env: { USER_DATA_PATH: "disk://user" },
		getFileSystemManager: () => makeDisk().fs,
		onHide: (callback) => {
			hide = callback;
		},
	};
	page.blaziumHostBridge.useProvider("wechat");
	page.blaziumHostBridge.bind("hidden", () => order.push("game"));
	page.BlaziumHostStorage.open(page.wx);
	page.BlaziumHostStorage.connect(() => order.push("save"));
	hide();
	assert.deepEqual(order, ["game", "save"]);
	await settle();
	assert.deepEqual(order, ["game", "save", "save"]);
}

// The sound of a platform. Its connect() returns nothing, and its buffers have no copyToChannel().
function makeSound() {
	const calls = [];
	const node = () => ({ targets: [], connect(target) {
		this.targets.push(target);
	} });
	return {
		calls,
		context: {
			destination: {},
			audioWorklet: {},
			createGain: node,
			createScriptProcessor: node,
			createBuffer: (channels, length) => {
				const data = Array.from({ length: channels }, () => new Float32Array(length));
				return { getChannelData: (channel) => data[channel] };
			},
			suspend: async () => calls.push("suspend"),
			resume: async () => calls.push("resume"),
		},
	};
}
for (const [provider, creator] of [["wechat", "createWebAudioContext"], ["douyin", "getAudioContext"], ["tiktok", "createWebAudioContext"]]) {
	const page = loadRuntime();
	const { context, calls } = makeSound();
	const events = {};
	const api = { [creator]: () => context };
	for (const name of ["onShow", "onHide", "onAudioInterruptionBegin", "onAudioInterruptionEnd"]) {
		api[name] = (callback) => {
			events[name] = callback;
		};
	}
	assert.equal(await page.BlaziumHostAudio.install(api, provider), true);
	const made = vm.runInContext("new window.AudioContext({ sampleRate: 48000 })", page);
	assert.equal(made, context);
	assert.equal(made.audioWorklet, undefined);
	assert.deepEqual([made.sampleRate, made.destination.channelCount], [44100, 2]);
	const [a, b] = [made.createGain(), made.createGain()];
	assert.equal(a.connect(b).connect(made.destination), made.destination);
	assert.deepEqual([a.targets, b.targets], [[b], [made.destination]]);
	const ended = () => {};
	a.addEventListener("ended", ended);
	assert.equal(a.onended, ended);
	a.removeEventListener("ended", ended);
	assert.equal(a.onended, null);
	const buffer = made.createBuffer(2, 3, 44100);
	buffer.copyToChannel(new Float32Array([1, 2]), 1, 1);
	assert.deepEqual(Array.from(buffer.getChannelData(1)), [0, 1, 2]);

	// A call that arrives in the background does not start the sound again when it ends.
	events.onHide();
	events.onAudioInterruptionBegin();
	events.onAudioInterruptionEnd();
	assert.deepEqual(calls, ["suspend", "suspend"]);
	events.onShow();
	assert.deepEqual(calls, ["suspend", "suspend", "resume"]);
}
{
	const page = loadRuntime();
	const warn = page.console.warn;
	page.console.warn = () => {};
	assert.equal(await page.BlaziumHostAudio.install({}, "wechat"), false);
	assert.equal(await page.BlaziumHostAudio.install({ createWebAudioContext: () => {
		throw new Error("too many");
	} }, "wechat"), false);
	page.console.warn = warn;
	assert.equal(page.AudioContext, undefined, "the engine stays silent");
}

// The text functions give what a browser gives, also for broken data.
{
	const page = loadRuntime();
	const native = new TextDecoder();
	const samples = ["", "plain", "\u00e4\u20ac\u{1f600}", "\ufeffmark", "x".repeat(10000)].map((text) => Array.from(Buffer.from(text)));
	let seed = 1;
	for (let i = 0; i < 3000; i++) {
		const first = [0x41, 0xc3, 0xe0, 0xe2, 0xed, 0xf0, 0xf4, 0x80, 0x9f, 0xa0, 0xbf, 0xff];
		samples.push(Array.from({ length: 6 }, () => first[(seed = (seed * 16807) % 2147483647) % first.length]));
	}
	const decoder = new page.TextDecoder("utf-8");
	for (const sample of samples) {
		assert.equal(decoder.decode(new Uint8Array(sample)), native.decode(new Uint8Array(sample)), `bytes ${sample.slice(0, 8)}`);
	}
	for (const text of ["\u00e4\u20ac\u{1f600}", "\ud800x"]) {
		assert.deepEqual(Array.from(new page.TextEncoder().encode(text)), Array.from(new TextEncoder().encode(text)));
	}
	assert.equal(new page.TextDecoder("utf-16le").decode(new Uint8Array([0x3d, 0xd8, 0x00, 0xde])), "\u{1f600}");
}

// Requests to a server. The engine writes the port, and WeChat refuses the usual one.
{
	const page = loadRuntime();
	const calls = [];
	page.fetch = async (url) => `file ${url}`;
	page.BlaziumHostNetwork.install({ request: (options) => calls.push(options) });
	assert.equal(await page.fetch("engine/blazium.zip"), "file engine/blazium.zip");

	const body = new Int8Array(Buffer.from('{"a":"\u00e4"}'));
	const pending = page.fetch("https://example.com:443/a:443?b=:443", { method: "POST", headers: [["Content-Type", "application/json"]], body });
	const [call] = calls;
	assert.deepEqual([call.url, call.method, call.responseType, call.data], ["https://example.com/a:443?b=:443", "POST", "arraybuffer", '{"a":"\u00e4"}']);
	assert.equal(call.header["Content-Type"], "application/json");
	call.success({ statusCode: 404, header: { "Content-Encoding": "gzip", "X-Test": "1", "Set-Cookie": ["a", "b"] }, data: new Uint8Array([1, 2, 3]).buffer });
	const answer = await pending;
	const headers = [];
	answer.headers.forEach((value, name) => headers.push(`${name}:${value}`));
	assert.deepEqual(headers, ["x-test:1", "set-cookie:a", "set-cookie:b"]);
	assert.equal(answer.status, 404);
	const reader = answer.body.getReader();
	assert.deepEqual(Array.from((await reader.read()).value), [1, 2, 3]);
	assert.equal((await reader.read()).done, true);

	page.fetch("https://example.com:8443/", { method: "PUT", body: new Int8Array([-1, 0, 5]) });
	assert.equal(calls[1].url, "https://example.com:8443/");
	assert.deepEqual(Array.from(new Uint8Array(calls[1].data)), [255, 0, 5]);
	const refused = page.fetch("https://other.example/", { method: "GET", body: null });
	assert.equal("data" in calls[2], false);
	calls[2].fail({ errMsg: "request:fail url not in domain list" });
	await assert.rejects(refused, /not in domain list/);
}

// A WebSocket.
{
	const page = loadRuntime();
	const calls = [];
	const makeTask = (options) => {
		const task = { options, sent: [], closed: [], events: {} };
		for (const name of ["onOpen", "onMessage", "onError", "onClose"]) {
			task[name] = (callback) => {
				task.events[name] = callback;
			};
		}
		task.send = (message) => task.sent.push(message);
		task.close = (message) => task.closed.push(message);
		calls.push(task);
		return task;
	};
	page.BlaziumHostNetwork.install({ connectSocket: makeTask });
	const connect = (...args) => {
		const socket = new page.WebSocket(...args);
		const events = [];
		for (const name of ["onopen", "onmessage", "onerror", "onclose"]) {
			socket[name] = (event) => events.push([name, event.code ?? event.data]);
		}
		return { socket, events, task: calls.at(-1) };
	};
	const { socket, events, task } = connect("wss://example.com:443/game", ["one", "two"]);
	assert.equal(task.options.url, "wss://example.com/game");
	assert.deepEqual(Array.from(task.options.protocols), ["one", "two"]);
	assert.notEqual(socket.readyState, socket.OPEN);
	task.events.onOpen({ header: { "Sec-WebSocket-Protocol": "two" } });
	assert.equal(socket.readyState, socket.OPEN);
	assert.equal(socket.protocol, "two");
	socket.send(new Uint8Array([9, 8, 7]).subarray(1));
	socket.send("text");
	assert.deepEqual(Array.from(new Uint8Array(task.sent[0].data)), [8, 7]);
	assert.equal(task.sent[1].data, "text");
	assert.equal(socket.bufferedAmount, 6);
	task.sent.forEach((message) => message.complete());
	assert.equal(socket.bufferedAmount, 0);
	task.events.onMessage({ data: "hello" });
	socket.close(3001, "destroyed");
	assert.equal(socket.readyState, socket.CLOSING);
	assert.deepEqual([task.closed[0].code, task.closed[0].reason], [3001, "destroyed"]);
	task.events.onClose({ code: 3001, reason: "destroyed" });
	assert.equal(socket.readyState, socket.CLOSED);
	assert.deepEqual(events, [["onopen", undefined], ["onmessage", "hello"], ["onclose", 3001]]);

	// A connection that fails reports the error and then the end, once.
	const error = page.console.error;
	page.console.error = () => {};
	const lost = connect("wss://example.com");
	lost.task.options.fail({ errMsg: "url not in domain list" });
	await settle();
	lost.task.events.onError({ errMsg: "again" });
	assert.deepEqual(lost.events, [["onerror", undefined], ["onclose", 1006]]);
	page.console.error = error;
}

// The keyboard of a platform.
{
	const page = loadRuntime();
	const calls = [];
	const events = {};
	const api = {};
	for (const name of ["showKeyboard", "hideKeyboard", "updateKeyboard"]) {
		api[name] = (options) => calls.push([name, options]);
	}
	for (const name of ["Input", "Confirm", "Complete"]) {
		api[`onKeyboard${name}`] = (callback) => {
			events[name] = (value) => callback({ value });
		};
	}
	const keyboard = page.BlaziumHostKeyboard;
	keyboard.open({});
	assert.equal(keyboard.available(), false);
	keyboard.open(api);
	assert.equal(keyboard.available(), true);
	let news = [];
	keyboard.init((text, cursor) => news.push(`${text} ${cursor}`), () => news.push("enter"));

	keyboard.show("ab", 0, 12);
	const { defaultValue, maxLength, multiple, confirmHold, keyboardType } = calls[0][1];
	assert.deepEqual([defaultValue, maxLength, multiple, confirmHold, keyboardType], ["ab", 12, false, false, "text"]);
	events.Input("abc");
	events.Input("abc\u{1f600}");
	events.Confirm("abc\u{1f600}");
	assert.deepEqual(news, ["abc 3", "abc\u{1f600} 4", "enter"]);

	// The game went to the next field before the news about the first one arrived.
	news = [];
	keyboard.hide();
	keyboard.show("", 2, -1);
	assert.deepEqual([calls.length, calls[1][0], calls[1][1].keyboardType, calls[1][1].maxLength], [2, "showKeyboard", "number", 65535]);
	events.Complete("abc");
	assert.deepEqual(news, []);
	events.Input("7");
	events.Complete("7*");
	assert.deepEqual(news, ["7 1", "7* 2"]);
	events.Input("8");
	assert.equal(news.length, 2, "a closed keyboard writes nothing");

	// Several lines: the button only closes the keyboard.
	news = [];
	keyboard.show("", 1, 0);
	assert.equal(calls[2][1].multiple, true);
	events.Confirm("a\nb");
	assert.deepEqual(news, ["a\nb 3"]);
	keyboard.hide();
	assert.equal(calls[3][0], "hideKeyboard");

	// A keyboard that did not open can be opened again.
	const warn = page.console.warn;
	page.console.warn = () => {};
	keyboard.show("", 0, 0);
	calls[4][1].fail({ errMsg: "no" });
	keyboard.show("", 0, 0);
	assert.equal(calls[5][0], "showKeyboard");
	page.console.warn = warn;
}

console.log("blazium host runtime tests passed");
