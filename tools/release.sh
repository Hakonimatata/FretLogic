#!/usr/bin/env bash
# Makes a release: tools/release.sh 1.2.0   (or: build.cmd release 1.2.0)
#   1. checks: version is MAJOR.MINOR.PATCH, on main, clean working tree, tag is new,
#      CHANGELOG.md has entries under "## Unreleased"
#   2. sets the version in CMakeLists.txt (the one place it lives: the app, the zip and the
#      installer read it from there) and turns "## Unreleased" into "## X.Y.Z - date"
#   3. builds, tests and packages (tools/package.sh); on failure both files are restored
#   4. commits "Release X.Y.Z" and tags vX.Y.Z (annotated, with the changelog section)
# Nothing is pushed. The script prints the commands for that at the end.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

VERSION="${1:-}"
die() { echo "ERROR: $*" >&2; exit 1; }
[[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "usage: tools/release.sh MAJOR.MINOR.PATCH (e.g. 1.2.0)"
TAG="v$VERSION"

BRANCH="$(git rev-parse --abbrev-ref HEAD)"
[ "$BRANCH" = "main" ] || die "releases are made from main (you are on '$BRANCH'). Merge your branch into main first."
[ -z "$(git status --porcelain)" ] || die "the working tree has uncommitted changes. Commit or stash them first."
git rev-parse -q --verify "refs/tags/$TAG" >/dev/null && die "tag $TAG already exists."

CURRENT="$(grep -m1 -oE 'VERSION [0-9]+\.[0-9]+\.[0-9]+' CMakeLists.txt | cut -d' ' -f2)"
newer() {  # is $1 > $2 (semver)?
    local IFS=.
    local -a a=($1) b=($2)
    for i in 0 1 2; do
        ((a[i] > b[i])) && return 0
        ((a[i] < b[i])) && return 1
    done
    return 1
}
newer "$VERSION" "$CURRENT" || die "$VERSION is not newer than the current version $CURRENT."

# The Unreleased section must say something.
NOTES="$(awk '/^## Unreleased/{f=1; next} /^## /{f=0} f' CHANGELOG.md | sed '/^[[:space:]]*$/d')"
[ -n "$NOTES" ] || die "CHANGELOG.md has nothing under '## Unreleased'. Describe the release there first."

restore() { git checkout -- CMakeLists.txt CHANGELOG.md; }
echo "== $CURRENT -> $VERSION"
sed -i -E "0,/VERSION [0-9]+\.[0-9]+\.[0-9]+/s//VERSION $VERSION/" CMakeLists.txt
sed -i -E "0,/^## Unreleased.*/s//## Unreleased\n\n## $VERSION - $(date +%Y-%m-%d)/" CHANGELOG.md

if ! bash tools/package.sh; then
    restore
    die "build, tests or packaging failed; CMakeLists.txt and CHANGELOG.md are restored."
fi
[ -f "dist/FretLogic-Setup-$VERSION.exe" ] || echo "NOTE: no installer was built (Inno Setup missing); the zip is in dist/."

git add CMakeLists.txt CHANGELOG.md
git commit -q -m "Release $VERSION"
git tag -a "$TAG" -m "FretLogic $VERSION" -m "$NOTES"
echo
echo "== Released $VERSION (commit $(git rev-parse --short HEAD), tag $TAG)"
ls -1 dist/*"$VERSION"* 2>/dev/null || true
echo
echo "Nothing is pushed. To publish:"
echo "  git push origin main $TAG"
echo "  gh release create $TAG dist/FretLogic-Setup-$VERSION.exe dist/FretLogic-$VERSION-win64.zip --title \"FretLogic $VERSION\" --notes-from-tag"
