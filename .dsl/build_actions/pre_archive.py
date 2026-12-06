"""Before DSL archives bin/, on macOS: sign the editor .app with your Developer ID and notarize it when those secrets
are set, then zip the .app into bin/ as the CI's create_zip.sh does, which post_archive.py publishes.

Replaces the CI's `Install the Apple certificate` and the signing, notarizing and zipping half of `Package Editor`
and `Package Templates`. The CI signs only the editor, so the templates are zipped unsigned. Every password reaches
`security` on its standard input and the notary key is a file, so no secret is ever on a command line."""

from __future__ import annotations

import base64
import json
import os
import pathlib
import secrets
import shutil
import subprocess

import blazium_ci

SIGNING_KEYS = ("BUILD_CERTIFICATE_BASE64", "P12_PASSWORD")
NOTARY_KEYS = ("NOTARY_KEY_P8", "NOTARY_KEY_ID", "NOTARY_ISSUER_ID")
# The CI's entitlements for a non-production editor; editor.entitlements is the production one.
ENTITLEMENTS = pathlib.Path("misc/dist/macos/editor_debug.entitlements")


def security_batch(in_commands: list[list[str]]) -> None:
    """Run `security` commands through `security -i`, so their passwords travel on stdin, not argv."""
    for command in in_commands:
        for word in command:
            if '"' in word or "\n" in word:
                raise SystemExit(
                    "A signing value holds a double quote or a line break, which `security -i` cannot "
                    "take. Export the certificate again with a password without them."
                )
    script = "".join(" ".join(f'"{word}"' for word in command) + "\n" for command in in_commands)
    result = subprocess.run(["security", "-i"], input=script, text=True, capture_output=True)
    # security -i exits 0 even when a command fails; each failure prints its own error line.
    errors = [
        line
        for line in (result.stdout + result.stderr).splitlines()
        if "error" in line.lower() or "failed" in line.lower()
    ]
    if result.returncode != 0 or errors:
        raise SystemExit(
            f"security failed setting up the signing keychain: {errors or result.returncode}. "
            "Check BUILD_CERTIFICATE_BASE64 (a base64 .p12 with its private key) and P12_PASSWORD."
        )


def sign(in_app: pathlib.Path, in_signing: dict[str, str], in_work: pathlib.Path, in_repo: pathlib.Path) -> None:
    """Sign the .app with the certificate in a keychain of this job's own, then delete the keychain."""
    keychain = in_work / "blazium-signing.keychain-db"
    certificate = in_work / "blazium-signing.p12"
    keychain_password = secrets.token_hex(24)
    certificate.write_bytes(base64.b64decode(in_signing["BUILD_CERTIFICATE_BASE64"]))
    certificate.chmod(0o600)
    try:
        security_batch(
            [
                ["create-keychain", "-p", keychain_password, str(keychain)],
                ["set-keychain-settings", "-lut", "21600", str(keychain)],
                ["unlock-keychain", "-p", keychain_password, str(keychain)],
                [
                    "import",
                    str(certificate),
                    "-k",
                    str(keychain),
                    "-P",
                    in_signing["P12_PASSWORD"],
                    "-f",
                    "pkcs12",
                    "-T",
                    "/usr/bin/codesign",
                ],
                [
                    "set-key-partition-list",
                    "-S",
                    "apple-tool:,apple:,codesign:",
                    "-s",
                    "-k",
                    keychain_password,
                    str(keychain),
                ],
            ]
        )
        identities = subprocess.run(
            ["security", "find-identity", "-v", "-p", "codesigning", str(keychain)],
            capture_output=True,
            text=True,
            check=True,
        ).stdout
        hashes = [line.split()[1] for line in identities.splitlines() if line.strip()[:2].rstrip(")").isdigit()]
        if len(hashes) != 1:
            raise SystemExit(
                f"The certificate gives {len(hashes)} code signing identities; expected one. "
                f"`security find-identity` said: {identities.strip()}"
            )
        subprocess.run(
            [
                "codesign",
                "--deep",
                "--force",
                "--options=runtime",
                "--verbose",
                "--timestamp",
                "--entitlements",
                str(in_repo / ENTITLEMENTS),
                "--keychain",
                str(keychain),
                "--sign",
                hashes[0],
                str(in_app),
            ],
            check=True,
        )
    finally:
        certificate.unlink(missing_ok=True)
        if keychain.exists():
            subprocess.run(["security", "delete-keychain", str(keychain)], check=True)


def zip_app(in_app: pathlib.Path, in_zip: pathlib.Path) -> None:
    """Zip the .app with its parent folder kept, the form notarytool and the CI's zip take."""
    in_zip.unlink(missing_ok=True)
    subprocess.run(["ditto", "-c", "-k", "--sequesterRsrc", "--keepParent", str(in_app), str(in_zip)], check=True)


def notarize(in_app: pathlib.Path, in_zip: pathlib.Path, in_notary: dict[str, str], in_work: pathlib.Path) -> None:
    """Submit the zip to Apple's notary service with an App Store Connect API key, wait, and staple the ticket."""
    key = in_work / f"AuthKey_{in_notary['NOTARY_KEY_ID']}.p8"
    key.write_text(in_notary["NOTARY_KEY_P8"], encoding="utf-8")
    key.chmod(0o600)
    try:
        result = subprocess.run(
            [
                "xcrun",
                "notarytool",
                "submit",
                str(in_zip),
                "--key",
                str(key),
                "--key-id",
                in_notary["NOTARY_KEY_ID"],
                "--issuer",
                in_notary["NOTARY_ISSUER_ID"],
                "--wait",
                "--output-format",
                "json",
            ],
            capture_output=True,
            text=True,
        )
        print(result.stdout + result.stderr)
        try:
            answer = json.loads(result.stdout)
        except ValueError:
            answer = {}
        if result.returncode != 0 or answer.get("status") != "Accepted":
            raise SystemExit(
                f"Notarization of {in_zip.name} ended {answer.get('status', 'without an answer')} "
                f"(exit {result.returncode}). `xcrun notarytool log {answer.get('id', '<id>')}` "
                "with the same key shows Apple's reasons."
            )
    finally:
        key.unlink(missing_ok=True)
    subprocess.run(["xcrun", "stapler", "staple", str(in_app)], check=True)


def main() -> None:
    name = blazium_ci.profile()
    if name is None or blazium_ci.PROFILES[name].os != "macos":
        print(f"{os.environ.get('DSL_CONFIGURATION')}: nothing to sign or zip before archiving (macOS profiles only).")
        return
    entry = blazium_ci.PROFILES[name]
    repo = pathlib.Path(os.environ["DSL_PROJECT_DIR"])
    work = pathlib.Path(os.environ["DSL_WORK_DIR"])
    work.mkdir(parents=True, exist_ok=True)
    apps = sorted((repo / "bin").glob("*.app"))
    if len(apps) != 1:
        raise SystemExit(f"Expected the one .app post_build.py packs in bin/, found {[app.name for app in apps]}.")
    app, archive = apps[0], blazium_ci.bin_zip(name)
    stored = blazium_ci.secrets()
    signing = blazium_ci.secret_group(stored, SIGNING_KEYS, "Signing the macOS editor")
    notary = blazium_ci.secret_group(stored, NOTARY_KEYS, "Notarizing the macOS editor")
    if entry.template or signing is None:
        if notary is not None and not entry.template:
            raise SystemExit(
                "The notary secrets are set but the signing ones are not; Apple notarizes only a "
                f"signed app. Set {', '.join(SIGNING_KEYS)} too, or remove the NOTARY_* secrets."
            )
        print(f"{app.name}: not signed ({'the CI signs only the editor' if entry.template else 'no signing secrets'}).")
    else:
        sign(app, signing, work, repo)
        if notary is None:
            print("Not notarized (no NOTARY_* secrets).")
        else:
            zip_app(app, archive)
            notarize(app, archive, notary, work)
    zip_app(app, archive)
    # The zip is the deliverable; the .app beside it would put the same files in the DSL artifact twice.
    shutil.rmtree(app)
    print(f"Zipped {app.name} as bin/{archive.name}")


if __name__ == "__main__":
    main()
