// Exports a small game for WeChat, Douyin and TikTok and starts it in a stand-in for the platforms.
// The stand-in is a browser worker without the parts that the platforms do not have: no document,
// no window, no fetch, no crypto. The screen, the touches and the files come only from the
// platform's own interface. It does not replace a test in the developer tool of a platform.
//
//   npm install --no-save playwright-core
//   node start.test.mjs <editor> <host template .zip>
//
// Needs Google Chrome and the "zip" and "unzip" programs.
import assert from "node:assert/strict";
import { execFileSync, spawnSync } from "node:child_process";
import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import zlib from "node:zlib";
import { chromium } from "playwright-core";

const here = path.dirname(fileURLToPath(import.meta.url));
const [editor, givenTemplate] = process.argv.slice(2).map((file) => path.resolve(file));
const work = fs.mkdtempSync(path.join(os.tmpdir(), "mini-game-"));
const VIEW = { width: 640, height: 360, ratio: 2 };

// A release adds the packed module. A template straight from the build does not have it yet.
const template = path.join(work, "template.zip");
fs.copyFileSync(givenTemplate, template);
const unpacked = path.join(work, "template");
execFileSync("unzip", ["-q", template, "-d", unpacked]);
const wasm = fs.readFileSync(path.join(unpacked, "blazium.wasm"));
if (!fs.existsSync(path.join(unpacked, "blazium.wasm.br"))) {
	const packed = zlib.brotliCompressSync(wasm, { params: { [zlib.constants.BROTLI_PARAM_QUALITY]: 5 } });
	fs.writeFileSync(path.join(unpacked, "blazium.wasm.br"), packed);
	execFileSync("zip", ["-q", template, "blazium.wasm.br"], { cwd: unpacked });
}

const project = path.join(work, "game");
fs.cpSync(path.join(here, "game"), project, { recursive: true });
const presets = path.join(project, "export_presets.cfg");
fs.writeFileSync(presets, fs.readFileSync(presets, "utf8").replaceAll("TEMPLATE", template.replaceAll("\\", "/")));
spawnSync(editor, ["--headless", "--path", project, "--import"], { timeout: 300000 });

// Runs in the worker.
function platform() {
	const page = self;
	const post = page.postMessage.bind(page);
	const say = (kind, ...args) => post({ kind, text: args.map((arg) => String((arg && arg.stack) || arg)).join(" ") });
	const { fetch: get, XMLHttpRequest: Request, WebAssembly: Wasm, Function: Compile, URL: Address } = page;
	const touches = {};
	page.addEventListener("unhandledrejection", (event) => say("error", event.reason));
	page.addEventListener("error", (event) => say("error", event.message));
	page.addEventListener("message", ({ data }) => {
		if (data.touch) {
			touches[data.touch]({ touches: [], changedTouches: [data.point], timeStamp: 0 });
			return;
		}
		start(data);
	});
	for (const level of ["log", "info", "warn", "error"]) {
		console[level] = (...args) => say(level, ...args);
	}

	function start({ provider, screen, view }) {
		const load = (file) => {
			const request = new Request();
			request.open("GET", `/package/${file}`, false);
			request.send();
			if (request.status !== 200) {
				throw new Error(`module not found: ${file}`);
			}
			return request.responseText;
		};
		// Every file is a module, so its variables are not global.
		const run = (file) => {
			const module = { exports: {} };
			const near = (name) => run(new Address(name, `http://x/${file}`).pathname.slice(1));
			new Compile("require", "module", "exports", `${load(file)}\n//# sourceURL=${file}`)(near, module, module.exports);
			return module.exports;
		};
		let canvases = 0;
		const api = {
			createCanvas: () => {
				canvases += 1;
				if (canvases > 1) {
					throw new Error("a second canvas was requested");
				}
				return screen;
			},
			getSystemInfoSync: () => ({ windowWidth: view.width, windowHeight: view.height, pixelRatio: view.ratio, platform: "android" }),
			loadSubpackage: ({ name, success, fail }) => {
				try {
					run(`${name}/game.js`);
					success({});
				} catch (err) {
					fail({ errMsg: String(err.stack || err) });
				}
			},
			getFileSystemManager: () => ({
				readFile: ({ filePath, success, fail }) => {
					get(`/package/${filePath}`).then(async (answer) => {
						if (answer.ok) {
							success({ data: await answer.arrayBuffer() });
						} else {
							fail({ errMsg: `no such file ${filePath}` });
						}
					});
				},
				readFileSync: (filePath) => {
					throw new Error(`no such file ${filePath}`);
				},
				writeFileSync: () => {},
			}),
			getRandomValues: ({ length, success }) => success({ randomValues: new Uint8Array(length).map((_, i) => (i * 7919) % 251).buffer }),
			onShow: () => {},
			onHide: () => {},
			onError: () => {},
		};
		for (const name of ["Start", "Move", "End", "Cancel"]) {
			api[`onTouch${name}`] = (callback) => {
				touches[name] = callback;
			};
		}
		const compiler = {
			instantiate: async (file, imports) => {
				if (typeof file !== "string") {
					throw new Error("the platform compiles only a file of the package");
				}
				const answer = await get(`/package/${file}?unpack`);
				return Wasm.instantiate(await answer.arrayBuffer(), imports);
			},
		};
		const missing = [
			"fetch", "XMLHttpRequest", "WebAssembly", "OffscreenCanvas", "Response", "Request", "Headers", "ReadableStream", "URL", "URLSearchParams", "Blob",
			"FileReader", "crypto", "performance", "navigator", "location", "indexedDB", "caches", "TextDecoder", "TextEncoder", "WebSocket", "AbortController",
			"importScripts", "Worker", "MessageChannel", "BroadcastChannel", "WorkerGlobalScope", "DedicatedWorkerGlobalScope", "WebGL2RenderingContext",
			"WebGLRenderingContext", "addEventListener", "removeEventListener", "dispatchEvent", "postMessage", "createImageBitmap", "atob", "btoa", "eval", "self",
		];
		for (const name of missing) {
			Object.defineProperty(page, name, { value: undefined, writable: true, configurable: true });
		}
		if (provider === "WeChat") {
			page.wx = api;
			page.WXWebAssembly = compiler;
		} else {
			page.TTWebAssembly = compiler;
			if (provider === "Douyin") {
				page.tt = api;
			} else {
				page.TTMinis = { game: api };
			}
		}
		page.GameGlobal = page;
		try {
			run("game.js");
		} catch (err) {
			say("error", err);
		}
	}
}

let packageDir = "";
const server = http.createServer((request, response) => {
	const url = new URL(request.url, "http://x");
	if (url.pathname === "/") {
		response.writeHead(200, { "content-type": "text/html" });
		response.end(`<body style="margin:0"><canvas style="width:${VIEW.width}px;height:${VIEW.height}px"></canvas>`);
		return;
	}
	if (url.pathname === "/platform.js") {
		response.writeHead(200, { "content-type": "text/javascript" });
		response.end(`(${platform})();`);
		return;
	}
	const file = path.join(packageDir, url.pathname.replace("/package/", ""));
	if (!url.pathname.startsWith("/package/") || !fs.existsSync(file)) {
		response.writeHead(404);
		response.end();
		return;
	}
	response.writeHead(200, url.search === "?unpack" ? { "content-encoding": "br" } : {});
	fs.createReadStream(file).pipe(response);
}).listen(0, "127.0.0.1");
await new Promise((resolve) => server.once("listening", resolve));

const browser = await chromium.launch({
	channel: "chrome",
	args: ["--use-gl=angle", "--use-angle=swiftshader", "--enable-unsafe-swiftshader", "--ignore-gpu-blocklist"],
});

// The color that the player sees at a point of the screen.
async function colorAt(page, x, y) {
	const picture = (await page.screenshot({ clip: { x, y, width: 1, height: 1 } })).toString("base64");
	return page.evaluate(async (data) => {
		const image = new Image();
		image.src = `data:image/png;base64,${data}`;
		await image.decode();
		const context = Object.assign(document.createElement("canvas"), { width: 1, height: 1 }).getContext("2d");
		context.drawImage(image, 0, 0);
		return Array.from(context.getImageData(0, 0, 1, 1).data).slice(0, 3).join(",");
	}, picture);
}

async function waitFor(what, check, log) {
	for (let i = 0; i < 240; i++) {
		if (await check()) {
			return;
		}
		await new Promise((resolve) => setTimeout(resolve, 250));
	}
	throw new Error(`${what} did not happen. Messages:\n${log.join("\n")}`);
}

let failed = false;
for (const provider of ["WeChat", "Douyin", "TikTok"]) {
	const page = await browser.newPage({ viewport: VIEW });
	try {
		packageDir = path.join(work, provider);
		fs.mkdirSync(packageDir);
		const result = spawnSync(editor, ["--headless", "--path", project, "--export-release", provider, path.join(packageDir, "game.json")], { encoding: "utf8", timeout: 600000 });
		assert.equal(result.status, 0, `the export ended with ${result.status}:\n${result.stdout}\n${result.stderr}`);
		assert.ok(zlib.brotliDecompressSync(fs.readFileSync(path.join(packageDir, "engine/blazium.wasm.br"))).equals(wasm), "the packed module differs from the template");

		const log = [];
		await page.exposeFunction("report", ({ kind, text }) => log.push(`${kind}: ${text}`));
		await page.goto(`http://127.0.0.1:${server.address().port}/`);
		await page.evaluate(({ provider, view }) => {
			const screen = document.querySelector("canvas").transferControlToOffscreen();
			window.platform = new Worker("/platform.js");
			window.platform.onmessage = (event) => window.report(event.data);
			window.platform.postMessage({ provider, screen, view }, [screen]);
		}, { provider, view: VIEW });

		await waitFor("The start of the game", () => log.some((line) => line.includes("MINI-GAME ready")), log);
		assert.ok(log.some((line) => line.includes("MINI-GAME ready (1280.0, 720.0)")), `wrong size of the screen:\n${log.join("\n")}`);
		const point = { identifier: 0, clientX: 150, clientY: 90, pageX: 150, pageY: 90 };
		const other = [500, 300];
		await waitFor("The picture", async () => (await colorAt(page, 150, 90)) === "0,255,0" && (await colorAt(page, ...other)) === "0,255,0", log);
		await page.evaluate((point) => {
			window.platform.postMessage({ touch: "Start", point });
			window.platform.postMessage({ touch: "End", point });
		}, point);
		await waitFor("The answer to the touch", async () => (await colorAt(page, 150, 90)) === "255,0,0", log);
		assert.ok(log.some((line) => line.includes("MINI-GAME touch (300.0, 180.0)")), `wrong place of the touch:\n${log.join("\n")}`);
		assert.equal(await colorAt(page, ...other), "0,255,0");
		const errors = log.filter((line) => /^error|ERROR/.test(line));
		assert.deepEqual(errors, [], "errors while the game ran");
		console.log(`ok: ${provider} exports, starts, draws and reacts to a touch`);
		log.filter((line) => /^warn|WARNING/.test(line)).forEach((line) => console.log(`   ${line}`));
	} catch (err) {
		failed = true;
		console.log(`FAILED: ${provider}\n${err.message}`);
	}
	await page.close();
}
await browser.close();
server.close();
fs.rmSync(work, { recursive: true, force: true });
process.exit(failed ? 1 : 0);
