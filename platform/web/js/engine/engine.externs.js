var Blazium;
var WebAssembly = {};

/**
 * Mini-game host page loader. Present only when the page is a host shell.
 * @type {{instantiateWasm: function(!Object, function(!Object, !Object)): *}|undefined}
 */
globalThis.BlaziumHostLoader;
WebAssembly.instantiate = function(buffer, imports) {};
WebAssembly.instantiateStreaming = function(response, imports) {};
