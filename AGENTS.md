# Release tags

When creating or moving a release tag, include the launcher version and release notes in the commit the tag will point to.

1. Set the top-level `version` in `port/port.json` to the tag without its leading `v`. The launcher adds that prefix. Leave dependency versions alone.
2. Find the previous published release on the same release line. Review `git log --reverse <previous-tag>..<target>` and the corresponding diff. For a moved tag, compare against the release before it. Exclude uncommitted changes and commits outside that range.
3. Write `.github/releases/<tag>.md` with the full tag in the filename. Group the changes by what players will notice, name affected platforms, mention any upgrade steps, and link the full comparison. Combine related commits and omit unsupported performance claims.
4. Reconfigure builds with the exact tag using `make port VERSION=<tag>`, `python3 tools/port/build_mobile.py <platform> --version <tag>` or CMake's `-DOB_VERSION=<tag>`. A cached build can retain an earlier label. Verify the launcher's `OPENBLOOD_VERSION` in the built executable and the version metadata in any signed mobile package before distributing it.
5. Check that the tag contains both files. The release workflow reads the notes when creating a GitHub release. When updating an existing release, reconcile the published notes with the file and preserve any manual additions.
