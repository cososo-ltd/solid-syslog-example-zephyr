#!/usr/bin/env bash
# Build and run every stage of a chain in one run.
#
#   IMAGE=<the Zephyr image> scripts/sweep.sh <ref> [out-dir]
#
# <ref> is a chain: the Baseline, which is its root commit, and one commit per
# stage, an evidence commit at the tip excepted. Each commit's message names its
# stage in a trailer, "Stage: <slug>", and no two name the same one.
#
# The stages run one after another in one container of IMAGE, in one west
# workspace made as the README's steps make it: each stage is checked out as the
# manifest repository, the workspace is updated to what its west.yml names, and
# scripts/sweep-stages.sh then has twister build it for both boards and run it,
# and runs the stage's own check of its page and its records under QEMU. IMAGE
# brings the toolchain, west and QEMU. The workspace is the stage's own.
#
# Writes <out-dir>/stages.csv, tools.txt, and under reports/ each stage's log,
# twister reports, resolved manifest and hardening report. Exits non-zero if the
# ref is not a chain, or any stage fails.
# MAP_ONLY=1 prints each stage's index, slug and commit and stops. It needs no
# IMAGE.
# PIN=<sha> sweeps every stage that names SolidSyslog against that commit in
# place of the one the stage pins, so a change to the library is tried before
# anything is committed. Reports from a sweep with it are not the branch's and
# are never committed as evidence.
set -euo pipefail

REF="${1:?usage: scripts/sweep.sh <ref> [out-dir]}"
OUT="${2:-sweep-out}"
TOOLS="$(cd "$(dirname "$0")" && pwd)"
SLUG='^[a-z0-9]+(-[a-z0-9]+)*$'

# Docker Desktop wants C:/... where Git Bash has /c/...
hostpath() { if command -v cygpath >/dev/null; then cygpath -m "$1"; else printf '%s' "$1"; fi; }
fail() { echo "sweep: $*" >&2; exit 1; }

# ---- map stages to commits ---------------------------------------------------
tip="$(git rev-parse --verify "$REF^{commit}")"
# A chain is one commit per stage, so a merge anywhere means it is not one.
[ -z "$(git rev-list --merges "$tip")" ] || fail "$REF is not linear: $(git rev-list --merges "$tip" | head -1) is a merge"
# The evidence commit changes evidence and nothing else. A tip that changes no
# file is a stage.
changed="$(git diff-tree --root --no-commit-id --name-only -r "$tip")"
if [ -n "$changed" ] && [ -z "$(grep -v '^evidence/' <<<"$changed" || true)" ]; then
    tip="$(git rev-parse "$tip^")"
fi
[ "$(git rev-list --max-parents=0 "$tip" | wc -l)" -eq 1 ] || fail "$REF has more than one root"

mapfile -t commits < <(git rev-list --first-parent --reverse "$tip")
n=${#commits[@]}
slugs=()
for k in "${!commits[@]}"; do
    c="${commits[$k]}"
    mapfile -t named < <(git log -1 --format='%(trailers:key=Stage,valueonly)' "$c" | sed '/^[[:space:]]*$/d')
    [ "${#named[@]}" -eq 1 ] || fail "$(git log -1 --format='%h %s' "$c") names ${#named[@]} stages in its message, and a commit of the chain names one"
    slug="${named[0]}"
    [[ "$slug" =~ $SLUG ]] || fail "$(git log -1 --format='%h %s' "$c") names its stage '$slug', which is not a slug"
    for earlier in "${slugs[@]}"; do
        [ "$earlier" != "$slug" ] || fail "two commits name the stage '$slug', the later $(git log -1 --format='%h %s' "$c")"
    done
    slugs+=("$slug")
done

if [ "${MAP_ONLY:-0}" = 1 ]; then
    for k in "${!commits[@]}"; do printf '%d %s %s %s\n' "$k" "${slugs[$k]}" "${commits[$k]}" "$(git log -1 --format=%s "${commits[$k]}")"; done
    exit 0
fi

IMAGE="${IMAGE:?IMAGE names the Zephyr image the stages run in}"
[ -z "${PIN:-}" ] || [[ "$PIN" =~ ^[0-9a-f]{40}$ ]] || fail "'$PIN' is not a full commit SHA"

# ---- run the stages ----------------------------------------------------------
mkdir -p "$OUT" && OUT="$(cd "$OUT" && pwd)"
rm -rf "$OUT/reports" "$OUT/stages.csv" "$OUT/tools.txt"
mkdir -p "$OUT/reports"
for k in "${!commits[@]}"; do printf '%d %s %s\n' "$k" "${slugs[$k]}" "${commits[$k]}"; done > "$OUT/stages.in"
[ -z "${PIN:-}" ] || echo "pin overridden to $PIN"
echo "sweeping $n stages in $IMAGE"

# The container reads the chain from this repository, which it does not write
# to, and is root so that it may install what the workspace's Python asks for.
# MSYS_NO_PATHCONV keeps Git Bash from rewriting the paths inside the container.
rc=0
MSYS_NO_PATHCONV=1 docker run --rm --user root \
    -v "$(hostpath "$(git rev-parse --path-format=absolute --git-common-dir)"):/chain.git:ro" \
    -v "$(hostpath "$TOOLS"):/tools:ro" \
    -v "$(hostpath "$OUT"):/out" \
    -e PIN="${PIN:-}" \
    "$IMAGE" bash /tools/sweep-stages.sh /chain.git /out || rc=$?
rm -f "$OUT/stages.in"

[ -f "$OUT/stages.csv" ] || fail "the container left no stages.csv (exit $rc)"
ran="$(awk 'NR > 1' "$OUT/stages.csv" | wc -l)"
failed="$(awk -F, 'NR > 1 && $4 !~ /^"PASS/' "$OUT/stages.csv" | wc -l)"
[ "$ran" -eq "$n" ] || fail "$ran of $n stages ran (exit $rc)"
[ "$failed" -eq 0 ] || fail "$failed of $n stages failed"
[ "$rc" -eq 0 ] || fail "the container exited $rc"
echo "$n of $n stages pass"
