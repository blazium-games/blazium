using System;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;

namespace GodotTools.Export
{
    internal static class ManagedCallbackLayout
    {
        // Different builds can ship the same NuGet version. Inspect metadata without
        // loading the published assembly or assuming the host and target pointer sizes match.
        private static string[] ReadFields(string path)
        {
            using var stream = File.OpenRead(path);
            using var pe = new PEReader(stream);
            var reader = pe.GetMetadataReader();
            foreach (var handle in reader.TypeDefinitions)
            {
                var type = reader.GetTypeDefinition(handle);
                if (!type.IsNested || !reader.StringComparer.Equals(type.Name, "UnmanagedCallbacks"))
                    continue;

                var parent = reader.GetTypeDefinition(type.GetDeclaringType());
                if (!reader.StringComparer.Equals(parent.Namespace, "Godot.NativeInterop") ||
                    !reader.StringComparer.Equals(parent.Name, "NativeFuncs"))
                    continue;

                return type.GetFields()
                    .Select(reader.GetFieldDefinition)
                    .Where(field => (field.Attributes & FieldAttributes.Static) == 0)
                    .Select(field => reader.GetString(field.Name))
                    .ToArray();
            }

            throw new InvalidDataException($"Cannot find the native callback table in '{path}'.");
        }

        public static void Validate(string editorApi, string publishedApi)
        {
            var expected = ReadFields(editorApi);
            var actual = ReadFields(publishedApi);
            if (!expected.SequenceEqual(actual))
            {
                throw new InvalidOperationException(
                    $"The published GodotSharp.dll uses an incompatible native callback layout ({actual.Length} entries, editor expects {expected.Length}). " +
                    "Use the NuGet source bundled with this editor, set NUGET_PACKAGES to a fresh directory for this engine version, " +
                    "then restart the editor, restore and export again.");
            }
        }
    }
}
