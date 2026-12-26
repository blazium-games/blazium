using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text;

#nullable enable

namespace Godot.NativeInterop
{
    internal static class ExceptionUtils
    {
        public static void PushError(string message)
        {
            GD.PushError(message);
        }

        private static void OnExceptionLoggerException(Exception loggerException, Exception exceptionToLog)
        {
            try
            {
                // This better not throw
                PushError(string.Concat("Exception thrown while trying to log another exception...",
                    "\n### Exception ###\n", exceptionToLog.ToString(),
                    "\n### Logger exception ###\n", loggerException.ToString()));
            }
            catch (Exception)
            {
                // Well, too bad...
            }
        }

        private readonly struct StackInfoTuple(string? file, string func, int line)
        {
            public string? File { get; } = file;
            public string Func { get; } = func;
            public int Line { get; } = line;
        }

        private static void CollectExceptionInfo(Exception exception, List<StackInfoTuple> globalFrames,
            StringBuilder excMsg)
        {
            if (excMsg.Length > 0)
                excMsg.Append(" ---> ");
            excMsg.Append(exception.GetType().FullName);
            excMsg.Append(": ");
            excMsg.Append(exception.Message);

            var innerExc = exception.InnerException;

            if (innerExc != null)
            {
                CollectExceptionInfo(innerExc, globalFrames, excMsg);
                globalFrames.Add(new("", "--- End of inner exception stack trace ---", 0));
            }

            var stackTrace = new StackTrace(exception, fNeedFileInfo: true);

            foreach (StackFrame frame in stackTrace.GetFrames())
            {
                DebuggingUtils.GetStackFrameMethodDecl(frame, out string methodDecl);
                globalFrames.Add(new(frame.GetFileName(), methodDecl, frame.GetFileLineNumber()));
            }
        }

        private static void SendToScriptDebugger(Exception e)
        {
            var globalFrames = new List<StackInfoTuple>();

            var excMsg = new StringBuilder();

            CollectExceptionInfo(e, globalFrames, excMsg);

            string file = globalFrames.Count > 0 ? globalFrames[0].File ?? "" : "";
            string func = globalFrames.Count > 0 ? globalFrames[0].Func : "";
            int line = globalFrames.Count > 0 ? globalFrames[0].Line : 0;
            string errorMsg = e.GetType().FullName ?? "";

            using godot_string nFile = Marshaling.ConvertStringToNative(file);
            using godot_string nFunc = Marshaling.ConvertStringToNative(func);
            using godot_string nErrorMsg = Marshaling.ConvertStringToNative(errorMsg);
            using godot_string nExcMsg = Marshaling.ConvertStringToNative(excMsg.ToString());

            using DebuggingUtils.godot_stack_info_vector stackInfoVector = default;

            stackInfoVector.Resize(globalFrames.Count);

            unsafe
            {
                for (int i = 0; i < globalFrames.Count; i++)
                {
                    DebuggingUtils.godot_stack_info* stackInfo = &stackInfoVector.Elements[i];

                    var globalFrame = globalFrames[i];

                    // Assign directly to element in Vector. This way we don't need to worry
                    // about disposal if an exception is thrown. The Vector takes care of it.
                    stackInfo->File = Marshaling.ConvertStringToNative(globalFrame.File);
                    stackInfo->Func = Marshaling.ConvertStringToNative(globalFrame.Func);
                    stackInfo->Line = globalFrame.Line;
                }

                NativeFuncs.godotsharp_internal_script_debugger_send_error(nFunc, nFile, line,
                    nErrorMsg, nExcMsg, godot_error_handler_type.ERR_HANDLER_ERROR, stackInfoVector);
            }
        }

        // The folder of the project on the computer that built the game.
        private static string? _projectFolder;

        private static void CollectStackFrames(Exception exception, List<StackFrame> frames)
        {
            if (exception.InnerException != null)
                CollectStackFrames(exception.InnerException, frames);

            frames.AddRange(new StackTrace(exception, fNeedFileInfo: true).GetFrames());
        }

        private static List<string> GetScriptPaths(StackFrame frame)
        {
            var paths = new List<string>();

            // The generated code that calls the script is inside its class too.
            if (frame.GetMethod()?.DeclaringType?.Name == "GodotInternal")
                return paths;

            // Lambdas and async methods are in a class of their own, inside the class of the script.
            for (Type? type = frame.GetMethod()?.DeclaringType; type != null && paths.Count == 0; type = type.DeclaringType)
            {
                foreach (var attribute in type.GetCustomAttributes<ScriptPathAttribute>(inherit: false))
                    paths.Add(attribute.Path);
            }

            return paths;
        }

        private static void FindProjectFolder(StackFrame frame)
        {
            string? file = frame.GetFileName()?.Replace('\\', '/');

            if (file == null)
                return;

            foreach (string path in GetScriptPaths(frame))
            {
                string relative = path["res://".Length..];

                if (file.EndsWith("/" + relative, StringComparison.Ordinal))
                    _projectFolder = file[..^relative.Length];
            }
        }

        // Returns null for code outside the project. A path like that can hold the name of a person.
        private static string? GetProjectPath(StackFrame frame)
        {
            string? file = frame.GetFileName()?.Replace('\\', '/');

            if (file == null)
            {
                // Without debug symbols, the script is still known, but not the line.
                var paths = GetScriptPaths(frame);
                return paths.Count == 1 ? paths[0] : null;
            }

            string? folder = _projectFolder;

            if (folder == null || !file.StartsWith(folder, StringComparison.Ordinal))
                return null;

            string relative = file[folder.Length..];
            return relative.StartsWith(".godot/", StringComparison.Ordinal) ? null : "res://" + relative; // Not generated code.
        }

        private static void ReportException(string text, Exception e)
        {
            var stackFrames = new List<StackFrame>();
            CollectStackFrames(e, stackFrames);

            foreach (StackFrame frame in stackFrames)
                FindProjectFolder(frame);

            var frames = new List<StackInfoTuple>();
            StackInfoTuple? place = null;

            foreach (StackFrame frame in stackFrames)
            {
                string? path = GetProjectPath(frame);
                DebuggingUtils.GetStackFrameMethodDecl(frame, out string methodDecl);
                var info = new StackInfoTuple(path ?? frame.GetFileName(), methodDecl, frame.GetFileLineNumber());
                frames.Add(info);

                // The first own code, because the exception often comes from inside a library.
                if (path != null)
                    place ??= info;
            }

            if (place == null && frames.Count > 0)
                place = frames[0];

            using godot_string nFile = Marshaling.ConvertStringToNative(place?.File ?? "");
            using godot_string nFunc = Marshaling.ConvertStringToNative(place?.Func ?? "");
            using godot_string nText = Marshaling.ConvertStringToNative(text);

            using DebuggingUtils.godot_stack_info_vector stackInfoVector = default;

            stackInfoVector.Resize(frames.Count);

            unsafe
            {
                for (int i = 0; i < frames.Count; i++)
                {
                    DebuggingUtils.godot_stack_info* stackInfo = &stackInfoVector.Elements[i];

                    // The Vector disposes of them, see SendToScriptDebugger().
                    stackInfo->File = Marshaling.ConvertStringToNative(frames[i].File);
                    stackInfo->Func = Marshaling.ConvertStringToNative(frames[i].Func);
                    stackInfo->Line = frames[i].Line;
                }
            }

            NativeFuncs.godotsharp_internal_report_exception(nFunc, nFile, place?.Line ?? 0, nText, stackInfoVector);
        }

        public static void LogException(Exception e)
        {
            try
            {
                if (NativeFuncs.godotsharp_internal_script_debugger_is_active().ToBool())
                {
                    SendToScriptDebugger(e);
                }
                else
                {
                    ReportException(e.ToString(), e);
                }
            }
            catch (Exception unexpected)
            {
                OnExceptionLoggerException(unexpected, e);
            }
        }

        public static void LogUnhandledException(Exception e)
        {
            try
            {
                if (NativeFuncs.godotsharp_internal_script_debugger_is_active().ToBool())
                {
                    SendToScriptDebugger(e);
                }

                // In this case, print it as well in addition to sending it to the script debugger
                ReportException("Unhandled exception\n" + e, e);
            }
            catch (Exception unexpected)
            {
                OnExceptionLoggerException(unexpected, e);
            }
        }

        [Conditional("DEBUG")]
        public unsafe static void DebugCheckCallError(godot_string_name method, IntPtr instance, godot_variant** args,
            int argCount, godot_variant_call_error error)
        {
            if (error.Error != godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_OK)
            {
                using godot_variant instanceVariant = VariantUtils.CreateFromGodotObjectPtr(instance);
                string where = GetCallErrorWhere(ref error, method, &instanceVariant, args, argCount);
                string errorText = GetCallErrorMessage(error, where, args);
                GD.PushError(errorText);
            }
        }

        [Conditional("DEBUG")]
        public unsafe static void DebugCheckCallError(in godot_callable callable, godot_variant** args, int argCount,
            godot_variant_call_error error)
        {
            if (error.Error != godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_OK)
            {
                using godot_variant callableVariant =
                    VariantUtils.CreateFromCallableTakingOwnershipOfDisposableValue(callable);
                string where = $"callable '{VariantUtils.ConvertToString(callableVariant)}'";
                string errorText = GetCallErrorMessage(error, where, args);
                GD.PushError(errorText);
            }
        }

        private unsafe static string GetCallErrorWhere(ref godot_variant_call_error error, godot_string_name method,
            godot_variant* instance, godot_variant** args, int argCount)
        {
            string? methodstr = null;
            string basestr = GetVariantTypeName(instance);

            if (method == GodotObject.MethodName.Call ||
                (basestr == "Godot.TreeItem" && method == TreeItem.MethodName.CallRecursive))
            {
                if (argCount >= 1)
                {
                    methodstr = VariantUtils.ConvertToString(*args[0]);
                    if (error.Error == godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_ERROR_INVALID_ARGUMENT)
                    {
                        error.Argument += 1;
                    }
                }
            }

            if (string.IsNullOrEmpty(methodstr))
            {
                methodstr = StringName.CreateTakingOwnershipOfDisposableValue(method);
            }

            return $"function '{methodstr}' in base '{basestr}'";
        }

        private unsafe static string GetCallErrorMessage(godot_variant_call_error error, string where,
            godot_variant** args)
        {
            switch (error.Error)
            {
                case godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_ERROR_INVALID_ARGUMENT:
                {
                    int errorarg = error.Argument;
                    // Handle the Object to Object case separately as we don't have further class details.
#if DEBUG
                    if (error.Expected == Variant.Type.Object && args[errorarg]->Type == error.Expected)
                    {
                        return $"Invalid type in {where}. The Object-derived class of argument {errorarg + 1} (" +
                               GetVariantTypeName(args[errorarg]) +
                               ") is not a subclass of the expected argument class.";
                    }
                    else if (error.Expected == Variant.Type.Array && args[errorarg]->Type == error.Expected)
                    {
                        return $"Invalid type in {where}. The array of argument {errorarg + 1} (" +
                               GetVariantTypeName(args[errorarg]) +
                               ") does not have the same element type as the expected typed array argument.";
                    }
                    else
#endif
                    {
                        return
                            $"Invalid type in {where}. Cannot convert argument {errorarg + 1} from {args[errorarg]->Type} to {error.Expected}.";
                    }
                }
                case godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_ERROR_TOO_MANY_ARGUMENTS:
                case godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_ERROR_TOO_FEW_ARGUMENTS:
                    return $"Invalid call to {where}. Expected {error.Expected} argument(s).";
                case godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_ERROR_INVALID_METHOD:
                    return $"Invalid call. Nonexistent {where}.";
                case godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_ERROR_INSTANCE_IS_NULL:
                    return $"Attempt to call {where} on a null instance.";
                case godot_variant_call_error_error.GODOT_CALL_ERROR_CALL_ERROR_METHOD_NOT_CONST:
                    return $"Attempt to call {where} on a const instance.";
                default:
                    return $"Bug, call error: #{error.Error}";
            }
        }

        private unsafe static string GetVariantTypeName(godot_variant* variant)
        {
            if (variant->Type == Variant.Type.Object)
            {
                GodotObject obj = VariantUtils.ConvertToGodotObject(*variant);
                if (obj == null)
                {
                    return "null instance";
                }
                else if (!GodotObject.IsInstanceValid(obj))
                {
                    return "previously freed";
                }
                else
                {
                    return obj.GetType().ToString();
                }
            }

            return variant->Type.ToString();
        }

        internal static void ThrowIfNullPtr(IntPtr ptr, [CallerArgumentExpression("ptr")] string? paramName = null)
        {
            if (ptr == IntPtr.Zero)
            {
                throw new ArgumentNullException(paramName);
            }
        }
    }
}
