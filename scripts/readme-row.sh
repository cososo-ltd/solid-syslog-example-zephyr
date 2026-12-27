#!/usr/bin/env bash
# Add a release's row to the Releases table of main's README.
#
#   scripts/readme-row.sh <README> <version> <tag-sha> <zephyr-version>
#
# The row follows the last release's, and the first release's follows the
# table's heading. A README that already names the release is left as it is.
set -euo pipefail

USAGE="usage: scripts/readme-row.sh <README> <version> <tag-sha> <zephyr-version>"
README="${1:?$USAGE}"
VERSION="${2:?$USAGE}"
TAG="${3:?$USAGE}"
ZEPHYR="${4:?$USAGE}"
STACK="${STACK:-solid-syslog-example-zephyr}"
HEADING='| Branch | SolidSyslog | Pinned at | Zephyr |'

fail() { echo "readme-row: $*" >&2; exit 1; }

[[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "'$VERSION' is not a version"
[[ "$TAG" =~ ^[0-9a-f]{40}$ ]] || fail "'$TAG' is not a full commit SHA"
[[ "$ZEPHYR" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?$ ]] || fail "'$ZEPHYR' is not a Zephyr release"
grep -Fxq "$HEADING" "$README" || fail "$README has no Releases table"
if grep -Fq "\`release/$VERSION\`" "$README"; then
    exit 0
fi

url="https://github.com/cososo-ltd/$STACK/tree/release/$VERSION"
row="| [\`release/$VERSION\`]($url) | $VERSION | \`${TAG:0:7}\` (\`v$VERSION\`) | $ZEPHYR |"
awk -v row="$row" -v heading="$HEADING" '
    $0 == heading { after = NR + 1 }
    /^\| \[`release\// { after = NR }
    { line[NR] = $0 }
    END { for (i = 1; i <= NR; i++) { print line[i]; if (i == after) print row } }
' "$README" > "$README.new"
mv "$README.new" "$README"
