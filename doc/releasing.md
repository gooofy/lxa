# Making a release

A release is a tag `vX.Y.Z`, a source archive with its checksum, and a short text on GitHub. There are no ready-made programs in it: for some parts of a built lxa the terms are not settled, see Phase 290 in [roadmap.md](../roadmap.md).

1. **Version**: `src/include/lxa_version.h`, the only place. CMake, `lxa --version` and the shell's first line take it from there. Also "Current Status" in `README.md` (`**Version X.Y.Z**`).
2. **CHANGELOG.md**: "Unreleased" becomes `## X.Y.Z`, with a summary of a few lines on top. No entry may be left under "Unreleased".
3. **Notes**: `doc/releases/X.Y.Z.md`, the text on GitHub. Links to files of the repository name the tag (`.../blob/vX.Y.Z/...`), so that they stay right.
4. Commit, run the whole test suite, have it reviewed, push to `main`.
5. **Check**: `tools/release.sh check` says everything that is not ready. It changes nothing.
6. **Try the archive**: `tools/release.sh build DIR`, with a directory outside of the checkout. Unpack it somewhere else, build and install it as [building.md](building.md) says, and start a command and a program with a window. The same commit always gives the same bytes (with the same gzip).
7. **Look**: `tools/release.sh publish --dry-run DIR` prints the commands.
8. **Publish**: `tools/release.sh publish DIR` checks and builds once more, shows what it is going to do and waits for `yes`. Then it makes the tag, pushes it, and makes the release with `gh`, which has to be logged in.

## When it stopped half-way

It stops at the first error. Start it again with the same command: it looks what exists here and on GitHub, says so, and does only the rest.

| It stopped | State | |
|---|---|---|
| before "yes", or with another answer | nothing happened | |
| at `git push` | the tag is only here | again, or take it back: `git tag -d vX.Y.Z` |
| at `gh release create` | the tag is on GitHub, the release is not | again. If `main` has gone on meanwhile: `git checkout vX.Y.Z` first |
| at the upload of the files | GitHub may have a draft | look at it, delete it as the script says, again |

A tag that is on GitHub is not moved: somebody may have it. If something is wrong with it, the next version puts it right.
