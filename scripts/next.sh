#!/usr/bin/env bash
# Write the chain again at a SolidSyslog commit and a Zephyr commit.
#
#   scripts/next.sh <library-sha> <zephyr-sha> <zephyr-version>
#
# The chain is origin/wip/next where it exists, and otherwise the newest
# origin/release/<version> without its evidence commit. It is the Baseline, which
# is the root commit, and one commit per stage. Every commit's west.yml pins
# Zephyr, and from the stage that adds SolidSyslog every commit's pins SolidSyslog
# too, so a pin that moves is written into each commit that names it and nothing
# is rebased: a commit keeps its message, its author and its date, and takes the
# commit written before it as its parent. No stage can fail to apply.
#
# A README quotes what the manifest pins, and names the branch it is read on, so
# each commit's README.md is written to match: SolidSyslog's commit, the Zephyr
# release in a boot banner, and the branch its west init takes.
#
# STAGES_FROM=<commit> takes the chain from that commit in place of either
# branch. PIN_LABEL=<name> writes the comment beside SolidSyslog's pin as a
# release's, "<name>", in place of a commit on main's. BRANCH=<name> is the
# branch the README names, in place of wip/next.
#
# Moves no ref and pushes nothing. Prints
#   source=<the ref the chain came from>
#   was=<its tip>
#   tip=<the tip of the chain as written>
# which the caller decides what to do with. A chain already at both pins is not
# written again, and tip is then its own. Any failure exits 1.
set -euo pipefail

USAGE="usage: scripts/next.sh <library-sha> <zephyr-sha> <zephyr-version>"
SHA="${1:?$USAGE}"
ZEPHYR="${2:?$USAGE}"
RELEASE="${3:?$USAGE}"
TOOLS="$(cd "$(dirname "$0")" && pwd)"
BRANCH="${BRANCH:-wip/next}"
ON_MAIN="a commit on SolidSyslog's main"
LABEL="${PIN_LABEL:-$ON_MAIN}"
LABEL_SHAPE="^[0-9A-Za-z ._'-]+\$"
MANIFEST=west.yml
README=README.md

fail() { echo "next: $*" >&2; exit 1; }
note() { echo "next: $*" >&2; }

[[ "$SHA" =~ ^[0-9a-f]{40}$ ]] || fail "'$SHA' is not a full commit SHA"
[[ "$ZEPHYR" =~ ^[0-9a-f]{40}$ ]] || fail "'$ZEPHYR' is not a full commit SHA"
[[ "$RELEASE" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?$ ]] || fail "'$RELEASE' is not a Zephyr release"
[[ "$BRANCH" =~ ^[0-9A-Za-z._/-]+$ ]] || fail "'$BRANCH' is not a branch name"
[[ "$LABEL" =~ $LABEL_SHAPE ]] || fail "'$LABEL' cannot be written beside a pin"

# ---- choose the chain --------------------------------------------------------
if [ -n "${STAGES_FROM:-}" ]; then
    source="$STAGES_FROM"
    git rev-parse -q --verify "$source^{commit}" >/dev/null || fail "'$source' is not a commit"
elif git rev-parse -q --verify "origin/wip/next^{commit}" >/dev/null; then
    source=origin/wip/next
else
    source="$(git for-each-ref --format='%(refname:short)' 'refs/remotes/origin/release/*' | sort -V | tail -1)"
    [ -n "$source" ] || fail "no origin/wip/next and no origin/release/ branch"
fi
was="$(git rev-parse "$source^{commit}")"

# The map checks the chain is linear, sets an evidence commit aside and holds
# every commit to one stage of its own.
map="$(MAP_ONLY=1 bash "$TOOLS/sweep.sh" "$was")" || fail "$source is not a chain of stages"
mapfile -t chain < <(echo "$map" | awk '{ print $3 }')
count="${#chain[@]}"
note "$count commits of $source, Baseline $(git log -1 --format=%h "${chain[0]}")"
printf 'source=%s\nwas=%s\n' "$source" "$was"

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
export GIT_INDEX_FILE="$WORK/index"

# The revision a manifest gives a project, and the comment beside it.
pinned() { # pinned <manifest> <project> <revision|comment>
    awk -v project="$2" -v want="$3" '
        /^[[:space:]]*-[[:space:]]+name:/ { name = $NF }
        /^[[:space:]]*revision:/ && name == project {
            if (want == "revision") { print $2 } else { sub(/^[^#]*#[[:space:]]*/, ""); print }
        }' "$1"
}

put() { # put <path> <file>, into the index
    git update-index --cacheinfo "100644,$(git hash-object -w --path="$1" "$2"),$1"
}

# ---- write each commit -------------------------------------------------------
parent=""
named=0
for k in "${!chain[@]}"; do
    c="${chain[$k]}"
    git read-tree "$c"
    git cat-file -e "$c:$MANIFEST" 2>/dev/null || fail "$(git log -1 --format='%h %s' "$c") has no $MANIFEST"
    git show "$c:$MANIFEST" > "$WORK/manifest.was"

    old_zephyr="$(pinned "$WORK/manifest.was" zephyr revision)"
    old_release="$(pinned "$WORK/manifest.was" zephyr comment)"
    old_library="$(pinned "$WORK/manifest.was" solid-syslog revision)"
    [[ "$old_zephyr" =~ ^[0-9a-f]{40}$ ]] || fail "$(git log -1 --format=%h "$c") does not pin Zephyr by commit"
    [[ "$old_release" =~ ^v[0-9] ]] || fail "$(git log -1 --format=%h "$c") does not say which release its Zephyr commit is"
    if [ -n "$old_library" ]; then
        [[ "$old_library" =~ ^[0-9a-f]{40}$ ]] || fail "$(git log -1 --format=%h "$c") does not pin SolidSyslog by commit"
        named=1
    else
        [ "$named" -eq 0 ] || fail "$(git log -1 --format=%h "$c") drops SolidSyslog, which the stage before it names"
    fi
    [ "$k" -gt 0 ] || [ -z "$old_library" ] || fail "the Baseline names SolidSyslog"

    awk -v zephyr="$ZEPHYR" -v release="$RELEASE" -v library="$SHA" -v label="$LABEL" '
        /^[[:space:]]*-[[:space:]]+name:/ { name = $NF }
        /^[[:space:]]*revision:/ && name == "zephyr" { sub(/revision:.*/, "revision: " zephyr " # v" release) }
        /^[[:space:]]*revision:/ && name == "solid-syslog" { sub(/revision:.*/, "revision: " library " # " label) }
        { print }' "$WORK/manifest.was" > "$WORK/manifest"
    put "$MANIFEST" "$WORK/manifest"

    if git cat-file -e "$c:$README" 2>/dev/null; then
        git show "$c:$README" > "$WORK/readme.was"
        sed -E \
            -e "s/Zephyr OS build ${old_release//./\\.}([^0-9A-Za-z.-]|\$)/Zephyr OS build v$RELEASE\\1/g" \
            -e "${old_library:+s/$old_library/$SHA/g}" \
            -e "s#--mr [^[:space:]]+#--mr $BRANCH#g" \
            "$WORK/readme.was" > "$WORK/readme"
        [ "$(grep -c -- "--mr $BRANCH\$" "$WORK/readme")" -eq 1 ] \
            || fail "the README of $(git log -1 --format=%h "$c") does not name its branch once, as west init's --mr"
        put "$README" "$WORK/readme"
    fi

    tree="$(git write-tree)"
    if [ "$tree" = "$(git rev-parse "$c^{tree}")" ] && [ "$parent" = "$(git rev-parse -q --verify "$c^" || true)" ]; then
        parent="$c"
        continue
    fi
    # The message as stored: git log would end it with a newline more.
    git cat-file commit "$c" | sed '1,/^$/d' > "$WORK/message"
    parent="$(GIT_AUTHOR_NAME="$(git log -1 --format=%an "$c")" \
              GIT_AUTHOR_EMAIL="$(git log -1 --format=%ae "$c")" \
              GIT_AUTHOR_DATE="$(git log -1 --format=%aI "$c")" \
              git commit-tree "$tree" ${parent:+-p "$parent"} -F "$WORK/message")"
done
[ "$named" -eq 1 ] || fail "no stage of $source names SolidSyslog"
unset GIT_INDEX_FILE

[ "$(git rev-list --count "$parent")" -eq "$count" ] || fail "the chain as written has $(git rev-list --count "$parent") of $count commits"
if [ "$parent" = "${chain[$((count - 1))]}" ]; then
    note "the chain is already at ${SHA:0:8} on Zephyr $RELEASE"
fi

printf 'tip=%s\n' "$parent"
