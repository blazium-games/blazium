"""After DSL stored the build's artifact: pack bin/ (macOS: the zip of the .app) as the CI's `<name>-<channel>.tar.gz`, upload it to the
DigitalOcean Space, and tell Cerebro it completed with its CDN URL and SHA-256.

Replaces the CI's tar step, do-spaces-action and cerebro-completed. Runs only for a profile configuration; the DSL
artifact (a zip of bin/) is kept by DSL either way."""
import os
import pathlib
import tarfile

import blazium_ci


def main() -> None:
    name = blazium_ci.profile()
    if name is None:
        print(f"{os.environ.get('DSL_CONFIGURATION')} is not a .dsl/scons.toml profile; nothing to publish.")
        return
    stored = blazium_ci.secrets()
    spaces = blazium_ci.secret_group(stored, blazium_ci.SPACES_KEYS, "Publishing to the CDN")
    cerebro = blazium_ci.secret_group(stored, blazium_ci.CEREBRO_KEYS, "Cerebro notification")
    if spaces is None:
        print("Publishing to the CDN is off (no DO_* secrets); the build's artifact stays in DSL only.")
        return
    artifact = blazium_ci.artifact_name(name)
    bin_dir = pathlib.Path(os.environ["DSL_PROJECT_DIR"]) / "bin"
    archive = pathlib.Path(os.environ["DSL_WORK_DIR"]) / f"{artifact}.tar.gz"
    with tarfile.open(archive, "w:gz") as tar:
        if blazium_ci.PROFILES[name].os == "macos":
            # The CI's macOS tarball holds only the zip of the .app that pre_archive.py made.
            mac_zip = blazium_ci.macos_zip(name)
            tar.add(mac_zip, arcname=f"./{mac_zip.name}")
        else:
            tar.add(bin_dir, arcname=".")
    folder = blazium_ci.cdn_folder(name)
    blazium_ci.spaces_put(spaces, archive, f"{folder}/{archive.name}")
    if cerebro is None:
        return
    version = os.environ.get("DSL_VERSION") or os.environ["DSL_COMMIT"]
    blazium_ci.cerebro_post(cerebro, f"/api/v1/enginebuilds/{os.environ['DSL_BUILD_UUID']}/completed/{artifact}", {
        "file_url": f"{spaces['CDN_URL'].rstrip('/')}/{folder}/{archive.name}",
        "version": version, "checksum": blazium_ci.sha256_of(archive)})


if __name__ == "__main__":
    main()
