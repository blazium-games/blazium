"""After the build's verdict: when it did not succeed and pre_build told Cerebro this job started, tell Cerebro it
failed, as the CI's cerebro-failed does."""

from __future__ import annotations

import json
import os

import blazium_ci


def main() -> None:
    result = os.environ["DSL_BUILD_RESULT"]
    if result == "success":
        return
    marker = blazium_ci.started_marker()
    cerebro = blazium_ci.secret_group(blazium_ci.secrets(), blazium_ci.CEREBRO_KEYS, "Cerebro notification")
    name = blazium_ci.profile()
    if (
        cerebro is None
        or name is None
        or not marker.is_file()
        or json.loads(marker.read_text(encoding="utf-8")).get("job") != os.environ["DSL_JOB_UUID"]
    ):
        print(f"Build {result}; Cerebro was not told this job started, so it is not told it failed.")
        return
    print(f"Build {result} in {os.environ.get('DSL_FAILED_PHASE')}: {os.environ.get('DSL_FAILURE_MESSAGE')}")
    for artifact in blazium_ci.artifacts(name):
        blazium_ci.cerebro_post(
            cerebro, f"/api/v1/enginebuilds/{os.environ['DSL_BUILD_UUID']}/failed/{artifact.name}", None
        )


if __name__ == "__main__":
    main()
