var Blazium;
var WebAssembly = {};

/**
 * Discord activity embed host. Present only when the page runs inside Discord.
 * @type {{isDiscordEmbed: function(): boolean}|undefined}
 */
Window.prototype.DiscordEmbed;

/**
 * Mini-game host page loader. Present only when the page is a host shell.
 * @type {{instantiateWasm: function(!Object, function(!Object, !Object)): *}|undefined}
 */
globalThis.BlaziumHostLoader;
WebAssembly.instantiate = function(buffer, imports) {};
WebAssembly.instantiateStreaming = function(response, imports) {};
