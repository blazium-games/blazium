#!/usr/bin/env python3

"""
Checks that an export fails when its C# project does not build, and that it works when the project builds.
It exports only the data pack, so it needs no export templates.

Usage: python misc/scripts/check_dotnet_export.py bin/blazium.linuxbsd.editor.x86_64.mono
"""

import subprocess
import sys
import tempfile
from pathlib import Path
from typing import Tuple

PLATFORMS = ["Linux", "Windows Desktop", "macOS", "Android", "iOS"]
SDK = "Blazium.NET.Sdk"

PROJECT = """config_version=5

[application]

config/name="Export"
config/features=PackedStringArray("C#")

[dotnet]

project/assembly_name="Export"
"""

SOLUTION = """Microsoft Visual Studio Solution File, Format Version 12.00
Project("{FAE04EC0-301F-11D3-BF4B-00C04F79EFBC}") = "Export", "Export.csproj", "{5B8E1F0A-3C52-4E0D-9F7B-2D6A1C4E8F90}"
EndProject
"""

CODE = """using Godot;

public partial class Main : Node
{
    public override void _Ready() => %s;
}
"""


def write_project(folder: Path, nupkgs: Path) -> None:
    version = next(nupkgs.glob(f"{SDK}.*.nupkg")).name[len(SDK) + 1 : -len(".nupkg")]
    (folder / "project.godot").write_text(PROJECT)
    (folder / "Export.sln").write_text(SOLUTION)
    (folder / "Export.csproj").write_text(
        f'<Project Sdk="{SDK}/{version}"><PropertyGroup><TargetFramework>net6.0</TargetFramework>'
        "<EnableDynamicLoading>true</EnableDynamicLoading></PropertyGroup></Project>\n"
    )
    (folder / "nuget.config").write_text(
        f'<configuration><packageSources><add key="engine" value="{nupkgs}" /></packageSources></configuration>\n'
    )
    presets = [
        f'[preset.{i}]\n\nname="{name}"\nplatform="{name}"\nrunnable=true\nexport_filter="all_resources"\n'
        f'include_filter=""\nexclude_filter=""\nexport_path=""\n\n[preset.{i}.options]\n'
        for i, name in enumerate(PLATFORMS)
    ]
    (folder / "export_presets.cfg").write_text("\n".join(presets))


def export(editor: Path, folder: Path, platform: str) -> Tuple[int, str]:
    result = subprocess.run(
        [editor, "--headless", "--path", folder, "--export-pack", platform, folder / "game.pck"],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        encoding="utf-8",
        errors="replace",
        timeout=600,
    )
    return result.returncode, result.stdout


def main() -> int:
    editor = Path(sys.argv[1]).resolve()
    failed = False
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        write_project(folder, editor.parent / "GodotSharp" / "Tools" / "nupkgs")

        cases = [("Linux", 'GD.Print("Ready")', True)]
        cases += [(platform, "ThisDoesNotExist()", False) for platform in PLATFORMS]
        for platform, code, builds in cases:
            (folder / "Main.cs").write_text(CODE % code)
            exit_code, log = export(editor, folder, platform)
            # A broken project has to fail because of the C# build, not for another reason.
            right = exit_code == 0 if builds else exit_code == 1 and "Failed to build project" in log
            state = "builds" if builds else "is broken"
            print(f"{'OK' if right else 'WRONG'}: {platform}, C# {state}, exit code {exit_code}")
            if not right:
                print(log)
                failed = True
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
