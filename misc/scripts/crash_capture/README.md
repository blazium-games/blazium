# Desktop crash capture fixture

This deliberately crashes disposable copies of a **game export template**.
Run it on a test machine. OS crash handling can still run, so use an isolated
account or VM with no private data. The fixture uses local capture, disables
uploads and disables the reporter window. It refuses to crash an editor or
write a dump outside its temporary profile.

## Run

Use a Blazium editor and a matching Linux or Windows x86-64 template built
with `crash_reporter=yes`. Start in this directory. Set `EDITOR` to the
editor executable and `TEMPLATE` to the unpacked template for this host.
Use paths outside the project for the pack and binary.

```sh
"$EDITOR" --headless --import
"$EDITOR" --headless --export-pack Linux /tmp/fixture.pck
python3 run.py "$TEMPLATE" /tmp/fixture.pck
```

On Windows use PowerShell and the console build of the editor.

```powershell
& $env:EDITOR --headless --import
& $env:EDITOR --headless --export-pack Linux "$env:TEMP/fixture.pck"
python run.py $env:TEMPLATE "$env:TEMP/fixture.pck"
```

The Linux preset only packs the platform-independent scene and script.
The template you pass to the runner determines the operating system and
debug or release behavior. The runner puts the pack next to the executable
so it works when path overrides are disabled.

## Read the result

Each case needs one minidump containing the expected fault and an exception
thread in its thread list. On Linux the runner also checks the thread ID
against the process ID to distinguish the main thread from a worker.
On Windows those IDs are independent, so the runner only checks that the
exception thread is present. A missing reporter, missing dump, duplicate
dump, timeout or invalid exception fails the run. Temporary profiles are
removed after each case.

The main and worker cases use `CrashReporter.induce_crash()`. On Linux a third
case sends SIGABRT to the isolated game after it confirms local capture.
The kernel can deliver that signal to any unblocked thread. Symbolication and delivery remain outside this fixture. Run `python -m unittest` here
to check the dump reader without launching a game.

## Windows aborts and stack exhaustion

Run `python windows_fault.py` from an x64 MSVC developer prompt. The Windows
template CI job also runs this check. It compiles the same Breakpad bridge
into a small executable with its own static C runtime. It runs disposable
children on the main thread and a worker, verifies the exception thread
and code, and checks that disabling capture and existing signal handlers
are respected. Each child writes only in a temporary directory.

A Windows CRT abort can bypass unhandled exception filters. The bridge
records `STATUS_FATAL_APP_EXIT` on SIGABRT before the CRT terminates the
process. This covers code using the engine's runtime. A DLL linked with
its own static CRT has separate signal handlers. Its abort can still end
the process without a dump. Stack exhaustion is tested with real recursion
and must produce `EXCEPTION_STACK_OVERFLOW`. Do not rely on a game callback
when the stack is exhausted.
