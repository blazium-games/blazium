// Checks that the export for WeChat, Douyin and TikTok warns about a package that the platform refuses.
//
//   node size.test.mjs <editor>
//
// The engine files of its template are only filler, so it needs no build of the web template.
// Needs the "zip" program.
import { execFileSync, spawnSync } from "node:child_process";
import crypto from "node:crypto";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";

const here = path.dirname(fileURLToPath(import.meta.url));
const editor = path.resolve(process.argv[2]);
const work = fs.mkdtempSync(path.join(os.tmpdir(), "mini-game-size-"));
const template = path.join(work, "template.zip");
const project = path.join(work, "game");
fs.cpSync(path.join(here, "game"), project, { recursive: true });
const presets = path.join(project, "export_presets.cfg");
fs.writeFileSync(presets, fs.readFileSync(presets, "utf8").replaceAll("TEMPLATE", template.replaceAll("\\", "/")));
spawnSync(editor, ["--headless", "--path", project, "--import"], { timeout: 300000 });

const MB = 1024 * 1024;
let failed = false;
// The folder name "engine" above the package must not change what counts as the main package.
const cases = [
	{ provider: "WeChat", engine: 29, warning: null },
	{ provider: "WeChat", engine: 31, warning: /The package has 31\.\d MB\. WeChat allows 30 MB\./ },
	{ provider: "Douyin", engine: 19, warning: null },
	{ provider: "Douyin", engine: 21, warning: /The package has 21\.\d MB\. Douyin allows 20 MB\./ },
	{ provider: "TikTok", engine: 29, warning: null },
	{ provider: "TikTok", engine: 31, warning: /The package has 31\.\d MB\. TikTok allows 30 MB\./ },
	{ provider: "TikTok", engine: 1, extra: 5, warning: /The files outside of the "engine" folder have 5\.\d MB\. TikTok allows 4 MB\./ },
];
cases.forEach(({ provider, engine, extra, warning }, i) => {
	const files = path.join(work, `template-${i}`);
	fs.mkdirSync(files);
	fs.writeFileSync(path.join(files, "blazium.js"), "// Filler.\n");
	fs.writeFileSync(path.join(files, "blazium.wasm.br"), crypto.randomBytes(engine * MB));
	fs.rmSync(template, { force: true });
	execFileSync("zip", ["-q", "-0", template, "blazium.js", "blazium.wasm.br"], { cwd: files });
	const target = path.join(work, "engine", String(i));
	fs.mkdirSync(target, { recursive: true });
	if (extra) {
		fs.writeFileSync(path.join(target, "extra.bin"), Buffer.alloc(extra * MB));
	}
	const result = spawnSync(editor, ["--headless", "--path", project, "--export-release", provider, path.join(target, "game.json")], { encoding: "utf8", timeout: 300000 });
	const messages = `${result.stdout}\n${result.stderr}`;
	const about = messages.split("\n").filter((line) => / MB\b/.test(line));
	const right = result.status === 0 && (warning ? about.some((line) => warning.test(line)) : about.length === 0);
	failed = failed || !right;
	console.log(`${right ? "ok" : "FAILED"}: ${provider}, engine ${engine} MB${extra ? `, other files ${extra} MB` : ""}: ${about.join(" | ") || "no size warning"}`);
	if (result.status !== 0) {
		console.log(messages);
	}
});
fs.rmSync(work, { recursive: true, force: true });
process.exit(failed ? 1 : 0);
