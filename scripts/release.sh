#!/usr/bin/env bash
# Build a release branch from wip/next, and build and run every stage of it.
#
#   IMAGE=<the Zephyr image> scripts/release.sh <version> <tag-sha> <zephyr-sha> <zephyr-version> <library> <out-dir>
#
#   <tag-sha>         the commit SolidSyslog's v<version> tag names
#   <zephyr-sha>      the Zephyr commit the release pins, and <zephyr-version>
#                     the release that commit is: scripts/pins.sh gives both,
#                     and IMAGE, for <tag-sha>
#   <library>         a clone of solid-syslog holding <tag-sha>
#
# The stages are origin/wip/next's. scripts/next.sh writes them again pinned at
# <tag-sha> and at <zephyr-sha>, with each README naming release/<version>, and
# scripts/sweep.sh then builds and runs every stage of what was written. The
# sweep's output is committed at the tip under evidence/, so the evidence is of
# the branch's own commits at the tag, and no earlier run is taken on trust.
#
# Moves no ref and pushes nothing. Writes to <out-dir> the sweep's output under
# sweep-out/, notes.md and README.md: the Release's description, and main's
# README with the release's row. Prints tip=<the evidence commit> and
# stages=<how many>.
#
# A release that must not be cut prints refused=<why> for each reason and exits 2:
#   exists   origin/release/<version> or this stack's v<version> tag is already there
#   tag      SolidSyslog's v<version> is not <tag-sha>
#   links    SolidSyslog's documentation at the tag does not link release/<version>
#   stages   a stage did not build, or did not pass its checks
# The first three are found before anything is built, and stop the release
# there. DRY_RUN=1 prints would-refuse=<why> in their place and builds the
# branch anyway, so any commit of SolidSyslog can be tried as if it were the
# tag. Any other failure exits 1.
# SWEEP=<command> is run in place of scripts/sweep.sh, for a test with no Docker.
set -euo pipefail

USAGE="usage: scripts/release.sh <version> <tag-sha> <zephyr-sha> <zephyr-version> <library> <out-dir>"
VERSION="${1:?$USAGE}"
TAG="${2:?$USAGE}"
ZEPHYR="${3:?$USAGE}"
ZEPHYR_VERSION="${4:?$USAGE}"
LIBRARY="${5:?$USAGE}"
OUT="${6:?$USAGE}"
TOOLS="$(cd "$(dirname "$0")" && pwd)"
STACK="${STACK:-solid-syslog-example-zephyr}"
IMAGE="${IMAGE:?IMAGE names the Zephyr image the stages run in}"

fail() { echo "release: $*" >&2; exit 1; }
note() { echo "release: $*" >&2; }
refusals=0
refuse() { # refuse <why> <message>
    refusals=$((refusals + 1))
    if [ "${DRY_RUN:-0}" = 1 ]; then echo "would-refuse=$1"; else echo "refused=$1"; fi
    note "$2"
}
library() { git -C "$LIBRARY" "$@"; }

[[ "$VERSION" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "'$VERSION' is not a version"
[[ "$TAG" =~ ^[0-9a-f]{40}$ ]] || fail "'$TAG' is not a full commit SHA"
library cat-file -e "$TAG^{commit}" 2>/dev/null || fail "$LIBRARY does not hold $TAG"
git rev-parse -q --verify "origin/wip/next^{commit}" >/dev/null || fail "there is no origin/wip/next"
mkdir -p "$OUT" && OUT="$(cd "$OUT" && pwd)"

# ---- the release is the one asked for, and not yet cut -----------------------
if git rev-parse -q --verify "origin/release/$VERSION^{commit}" >/dev/null; then
    refuse exists "release/$VERSION is already at $(git rev-parse --short "origin/release/$VERSION")"
fi
if git rev-parse -q --verify "refs/tags/v$VERSION^{commit}" >/dev/null; then
    refuse exists "this stack's v$VERSION tag is already at $(git rev-parse --short "refs/tags/v$VERSION^{commit}")"
fi
tagged="$(library rev-parse -q --verify "refs/tags/v$VERSION^{commit}" || true)"
if [ "$tagged" != "$TAG" ]; then
    refuse tag "SolidSyslog's v$VERSION is ${tagged:-not a tag}, not $TAG"
fi

# ---- SolidSyslog's documentation at the tag links this release ----------------
branch_url="https://github.com/cososo-ltd/$STACK/tree/release"
linked="$(library grep -ohE "$branch_url/[0-9A-Za-z._-]+" "$TAG" -- README.md docs | sed "s#^$branch_url/##; s#[.]\$##" | sort -u | paste -sd' ' - || true)"
if [ "$linked" != "$VERSION" ]; then
    refuse links "SolidSyslog's documentation at $TAG links release/ ${linked:-nothing}, not $VERSION alone"
fi

if [ "$refusals" -gt 0 ] && [ "${DRY_RUN:-0}" != 1 ]; then
    exit 2
fi

# ---- the stages, pinned at the tag --------------------------------------------
source="$(git rev-parse "origin/wip/next^{commit}")"
STAGES_FROM="$source" PIN_LABEL="v$VERSION" BRANCH="release/$VERSION" \
    bash "$TOOLS/next.sh" "$TAG" "$ZEPHYR" "$ZEPHYR_VERSION" > "$OUT/next.out" || fail "the stages could not be written at the tag"
branch="$(sed -n 's/^tip=//p' "$OUT/next.out")"
rm -f "$OUT/next.out"
[ -n "$branch" ] || fail "scripts/next.sh named no tip"
mapfile -t chain < <(MAP_ONLY=1 bash "$TOOLS/sweep.sh" "$source" | awk '{ print $3 }')
mapfile -t released < <(git rev-list --first-parent --reverse "$branch")
n=${#released[@]}
[ "$n" -eq "${#chain[@]}" ] || fail "the release has $n commits and wip/next has ${#chain[@]}"
for k in "${!chain[@]}"; do
    differing="$(git diff --name-only "${chain[$k]}" "${released[$k]}" | grep -Fxv -e west.yml -e README.md | paste -sd' ' - || true)"
    [ -z "$differing" ] || fail "stage $k differs from wip/next's in $differing"
done

# ---- build and run every stage of it -----------------------------------------
# At the pins just written, whatever the caller's environment holds.
unset PIN
swept=0
IMAGE="$IMAGE" bash "${SWEEP:-$TOOLS/sweep.sh}" "$branch" "$OUT/sweep-out" >&2 || swept=$?
[ -f "$OUT/sweep-out/stages.csv" ] || fail "the sweep left no stages.csv (exit $swept)"
mapfile -t ran < <(awk -F, 'NR > 1 { print $3 }' "$OUT/sweep-out/stages.csv")
[ "${ran[*]}" = "${released[*]}" ] || fail "the sweep ran ${#ran[@]} commits, and not the $n of the release"
unpassed="$(awk -F, 'NR > 1 && $4 !~ /^"PASS/ { printf "%s%02d-%s", (c++ ? ", " : ""), $1, $2 }' "$OUT/sweep-out/stages.csv")"
if [ -n "$unpassed" ]; then
    refuse stages "the sweep did not pass $unpassed"
elif [ "$swept" -ne 0 ]; then
    fail "the sweep exited $swept with every stage passing"
fi
if [ "$refusals" -gt 0 ] && [ "${DRY_RUN:-0}" != 1 ]; then
    exit 2
fi

# ---- the evidence commit ------------------------------------------------------
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
passed="$(awk -F, 'NR > 1 && $4 ~ /^"PASS/ { c++ } END { print c + 0 }' "$OUT/sweep-out/stages.csv")"
cat > "$WORK/message" <<EOF
evidence: the $VERSION sweep, every stage built and run in one run

The output of the run that cut this release, unedited. stages.csv is each
stage's verdict, tools.txt the tools the stages were built with, and reports/
holds each stage's log, twister's reports, its manifest with every project
resolved to a commit, and Zephyr's hardening report on its build. $passed of $n
stages pass.

The run built and ran this branch's own commits, which pin SolidSyslog at
${TAG:0:8}, the commit its v$VERSION tag names, and Zephyr $ZEPHYR_VERSION at
${ZEPHYR:0:8}. It ran them in the image SolidSyslog's CI builds its Zephyr
targets in at that tag:
$IMAGE
EOF

export GIT_INDEX_FILE="$WORK/index"
git read-tree "$branch"
while IFS= read -r -d '' file; do
    path="evidence/${file#"$OUT/sweep-out"/}"
    git update-index --add --cacheinfo "100644,$(git hash-object -w --path="$path" "$file"),$path"
done < <(find "$OUT/sweep-out" -type f -print0 | sort -z)
tip="$(git commit-tree "$(git write-tree)" -p "$branch" -F "$WORK/message")"
unset GIT_INDEX_FILE

# ---- what the Release says, and main's README with its row --------------------
cat > "$OUT/notes.md" <<EOF
The SolidSyslog $VERSION integration on Zephyr $ZEPHYR_VERSION: the Baseline and one commit per stage on [\`release/$VERSION\`]($branch_url/$VERSION), pinned to SolidSyslog [\`v$VERSION\`](https://github.com/cososo-ltd/solid-syslog/tree/v$VERSION) (\`${TAG:0:8}\`) and to Zephyr [\`v$ZEPHYR_VERSION\`](https://github.com/zephyrproject-rtos/zephyr/tree/v$ZEPHYR_VERSION) (\`${ZEPHYR:0:8}\`).

\`sweep-$VERSION.zip\` is the output of the run that built and ran every stage of the branch ($passed/$n pass), also committed at the branch tip under \`evidence/\`.
EOF

git show origin/main:README.md > "$OUT/README.md"
STACK="$STACK" bash "$TOOLS/readme-row.sh" "$OUT/README.md" "$VERSION" "$TAG" "$ZEPHYR_VERSION"

printf 'tip=%s\nstages=%s\n' "$tip" "$n"
