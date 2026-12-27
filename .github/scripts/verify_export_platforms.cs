#:property PublishAot=false

using System;
using System.Collections;
using System.IO;
using System.Reflection;

// A Linux-built editor API is also shipped with Windows editors.
string api = Path.GetFullPath(args[0]);
var core = Assembly.LoadFrom(Path.Combine(api, "GodotSharp.dll"));
var editor = Assembly.LoadFrom(Path.Combine(api, "GodotSharpEditor.dll"));
const BindingFlags flags = BindingFlags.Static | BindingFlags.NonPublic | BindingFlags.Public;
editor.GetType("Godot.EditorConstructors", true)!.GetMethod("AddEditorConstructors", flags)!.Invoke(null, null);
var constructors = (IDictionary)core.GetType("Godot.Constructors", true)!
    .GetField("BuiltInMethodConstructors", flags)!.GetValue(null)!;

Check("EditorExportPlatformWindowsInterDVD", "EditorExportPlatform");
Check("EditorExportPlatformWindowsLiveWallpaper", "EditorExportPlatformWindows");
Check("EditorExportPlatformWindowsScreensaver", "EditorExportPlatformWindows");

void Check(string name, string parent)
{
    if (constructors[parent] == null || !Equals(constructors[name], constructors[parent]))
        throw new InvalidOperationException($"Expected {name} to use the {parent} wrapper in the Linux-built API.");
}
