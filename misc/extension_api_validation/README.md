This folder contains files with the expected output of `--validate-extension-api` when run against the `extension_api.json`.

Only lines that start with "Validate extension JSON:" matter, everything else is considered a comment and ignored. They
should instead be used to justify these changes and describe how users should work around these changes.

Add new entries to the `{TAG}` folder.

Run `bash misc/scripts/validate_extension_api.sh path/to/editor` from the repository root
with wget and jq installed. Each reference must match its version tag and contain a
nonempty class list. If the raw download fails, the script tries GitHub's contents
API at the same tag. A missing reference fails the check separately from API changes.
