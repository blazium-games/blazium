// Checks that an exported game knows the platform it was exported for: OS.has_feature() and
// project settings with the name of the platform.
//
//   node features.test.mjs <editor>
//
// Exports only the pack, so it needs no template. The editor then plays the pack like a game.
import { spawnSync } from "node:child_process";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";

const editor = path.resolve(process.argv[2]);
const work = fs.mkdtempSync(path.join(os.tmpdir(), "features-"));
const project = path.join(work, "game");
fs.mkdirSync(project);

// The preset, its custom features and every feature of the list below that the game has to know.
const portals = ["Discord", "YouTube", "Telegram", "Reddit", "Newgrounds", "CrazyGames", "Poki", "Meta", "GameDistribution", "Betacade", "Playgama"];
const miniGames = ["WeChat", "Douyin", "TikTok"];
const cases = [
	{ name: "Web", platform: "Web", custom: "", known: [] },
	...portals.map((platform) => ({ name: platform, platform, custom: "", known: [platform.toLowerCase()] })),
	...miniGames.map((platform) => ({ name: platform, platform, custom: "", known: [platform.toLowerCase(), "minigame"] })),
	{ name: "Reddit with own features", platform: "Reddit", custom: "reddit, beta", known: ["reddit", "beta"] },
];
const words = [...portals, ...miniGames, "minigame", "beta"].map((word) => word.toLowerCase());

fs.writeFileSync(path.join(project, "project.godot"), `config_version=5

[application]

config/name="Features test"
run/main_scene="res://main.tscn"

[check]

${["plain", ...words].map((word) => `value${word === "plain" ? "" : `.${word}`}="${word}"`).join("\n")}
`);
fs.writeFileSync(path.join(project, "main.tscn"), `[gd_scene load_steps=2 format=3]

[ext_resource type="Script" path="res://main.gd" id="1"]

[node name="Main" type="Node"]
script = ExtResource("1")
`);
fs.writeFileSync(path.join(project, "main.gd"), `extends Node


func _ready() -> void:
	var known: Array[String] = []
	for word: String in ${JSON.stringify(words)}:
		if OS.has_feature(word):
			known.append(word)
	print("KNOWN ", ",".join(known), " SETTING ", ProjectSettings.get_setting_with_override("check/value"))
	get_tree().quit()
`);
fs.writeFileSync(path.join(project, "export_presets.cfg"), cases.map(({ name, platform, custom }, i) => `[preset.${i}]

name="${name}"
platform="${platform}"
runnable=true
custom_features="${custom}"
export_filter="all_resources"

[preset.${i}.options]
`).join("\n"));

const run = (...args) => {
	const result = spawnSync(editor, ["--headless", ...args], { cwd: work, encoding: "utf8", timeout: 300000 });
	return `${result.stdout}\n${result.stderr}`;
};
run("--path", project, "--import");

let failed = false;
cases.forEach(({ name, known }, i) => {
	const pack = path.join(work, `${i}.pck`);
	const messages = run("--path", project, "--export-pack", name, pack);
	const answer = fs.existsSync(pack) ? run("--main-pack", pack) : messages;
	const [, features, setting] = answer.match(/^KNOWN (\S*) SETTING (\S+)/m) || [];
	const wrong = features === undefined
		? `no answer:\n${answer}`
		: features.split(",").sort().join() !== [...known].sort().join()
			? `the game knows "${features}" instead of "${known}"`
			: !(known.length ? known : ["plain"]).includes(setting) && `the game reads the setting for "${setting}"`;
	failed = failed || Boolean(wrong);
	console.log(wrong ? `FAILED: ${name}: ${wrong}` : `ok: ${name}: ${features || "no platform"}`);
});
fs.rmSync(work, { recursive: true, force: true });
process.exit(failed ? 1 : 0);
