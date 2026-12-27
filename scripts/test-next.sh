#!/usr/bin/env bash
# Tests scripts/next.sh, and the map scripts/sweep.sh makes for it, against a
# scratch chain: a Baseline and two stages on release/0.1.0 with an evidence
# commit at its tip.
#
#   scripts/test-next.sh
set -uo pipefail

TOOLS="$(cd "$(dirname "$0")" && pwd)"
SCRATCH="$(mktemp -d)"
trap 'rm -rf "$SCRATCH"' EXIT
export GIT_AUTHOR_NAME=Test GIT_AUTHOR_EMAIL=test@example.invalid
export GIT_COMMITTER_NAME=Test GIT_COMMITTER_EMAIL=test@example.invalid

OLD_SHA=1111111111111111111111111111111111111111
NEW_SHA=2222222222222222222222222222222222222222
NEWER_SHA=3333333333333333333333333333333333333333
OLD_ZEPHYR=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
NEW_ZEPHYR=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb

failures=0
check() { # check <what> <command...>
    if "${@:2}" >/dev/null 2>&1; then echo "ok    $1"; else echo "FAIL  $1"; failures=$((failures + 1)); fi
}
value() { sed -n "s/^$1=//p" "$SCRATCH/out"; }
run_next() { (cd "$SCRATCH/stack" && git fetch -q --prune origin && bash "$TOOLS/next.sh" "$@") > "$SCRATCH/out" 2> "$SCRATCH/err"; }
refuses() { ! run_next "$@"; }
at() { git -C "$SCRATCH/stack" show "$1:$2"; }
says() { at "$1" "$2" | grep -Fq -- "$3"; }
lacks() { ! says "$@"; }

commit() { # commit <subject> <slug>
    git add -A && git commit -q -m "$1

Stage: $2"
}

# ---- the scratch chain -------------------------------------------------------
git init -q --bare "$SCRATCH/origin.git"
git init -q "$SCRATCH/seed" && cd "$SCRATCH/seed" || exit 1
mkdir -p app
cat > west.yml <<EOF
manifest:
  projects:
    - name: zephyr
      remote: zephyrproject-rtos
      revision: $OLD_ZEPHYR # v4.5.1
      import:
        name-allowlist:
          - mbedtls
  self:
    path: example
EOF
cat > README.md <<'EOF'
# The application

```sh
west init -m https://example.invalid/example --mr release/0.1.0
```

```text
*** Booting Zephyr OS build v4.5.1 ***
```
EOF
echo "int main(void) { return 0; }" > app/main.c
commit "Baseline: an application" baseline

sed -i "s|  self:|    - name: solid-syslog\n      remote: cososo-ltd\n      revision: $OLD_SHA # v0.1.0\n      path: modules/lib/solid-syslog\n  self:|" west.yml
printf '\nThe manifest pins SolidSyslog at %s.\n' "$OLD_SHA" >> README.md
echo "/* logs */" >> app/main.c
GIT_AUTHOR_NAME="Stage Author" GIT_AUTHOR_DATE="2026-01-02T03:04:05+00:00" commit "feat: send records" send

echo "/* keeps */" >> app/main.c
commit "feat: keep records" keep
stages="$(git rev-parse HEAD)"

mkdir evidence && echo "index,slug,commit,verdict" > evidence/stages.csv
git add -A && git commit -q -m "evidence: the 0.1.0 sweep"
git branch -M release/0.1.0
git remote add origin "$SCRATCH/origin.git"
git push -q origin release/0.1.0
git clone -q "$SCRATCH/origin.git" "$SCRATCH/stack" 2>/dev/null
cd "$SCRATCH" || exit 1

# ---- the map -----------------------------------------------------------------
map="$(cd "$SCRATCH/stack" && MAP_ONLY=1 bash "$TOOLS/sweep.sh" origin/release/0.1.0)"
check "the map sets the evidence commit aside" test "$(echo "$map" | wc -l)" -eq 3
check "the map names each stage by its trailer" test "$(echo "$map" | awk '{ printf "%s ", $2 }')" = "baseline send keep "
check "the map's last commit is the last stage" test "$(echo "$map" | awk 'END { print $3 }')" = "$stages"
# A tip that changes no file is not the evidence commit, which changes evidence.
nothing="$(git -C "$SCRATCH/stack" commit-tree "$stages^{tree}" -p "$stages" -m "feat: nothing yet

Stage: nothing")"
check "a stage that changes nothing is still a stage" test "$(cd "$SCRATCH/stack" && MAP_ONLY=1 bash "$TOOLS/sweep.sh" "$nothing" | wc -l)" -eq 4

# ---- seeded from the release branch ------------------------------------------
check "next.sh runs with no wip/next" run_next "$NEW_SHA" "$NEW_ZEPHYR" 4.6.0
tip="$(value tip)"
check "the chain came from the release branch" test "$(value source)" = origin/release/0.1.0
check "was is the release branch's tip" test "$(value was)" = "$(git -C "$SCRATCH/stack" rev-parse origin/release/0.1.0)"
check "the evidence commit is left behind" test "$(git -C "$SCRATCH/stack" rev-list --count "$tip")" -eq 3
check "every commit pins Zephyr at the new commit" says "$tip~2" west.yml "revision: $NEW_ZEPHYR # v4.6.0"
check "the tip pins Zephyr at the new commit" says "$tip" west.yml "revision: $NEW_ZEPHYR # v4.6.0"
check "the Baseline names no SolidSyslog" lacks "$tip~2" west.yml solid-syslog
check "the first stage pins SolidSyslog on main" says "$tip~1" west.yml "revision: $NEW_SHA # a commit on SolidSyslog's main"
check "the last stage pins SolidSyslog on main" says "$tip" west.yml "revision: $NEW_SHA # a commit on SolidSyslog's main"
check "nothing still names the old commits" lacks "$tip" west.yml "$OLD_SHA"
check "the README quotes the new SolidSyslog commit" says "$tip" README.md "pins SolidSyslog at $NEW_SHA."
check "the README's banner is the new Zephyr's" says "$tip~2" README.md "Booting Zephyr OS build v4.6.0 ***"
check "the README names wip/next" says "$tip~2" README.md "--mr wip/next"
# Hashed, because a command substitution drops the newlines a message ends with.
message() { git -C "$1" cat-file commit "$2" | sed '1,/^$/d' | git hash-object --stdin; }
check "a stage keeps its message" test "$(message "$SCRATCH/stack" "$tip~1")" = "$(message "$SCRATCH/seed" "$stages~1")"
check "a stage keeps its author" test "$(git -C "$SCRATCH/stack" log -1 --format=%an "$tip~1")" = "Stage Author"
# As seconds and a zone: how git writes an ISO date at UTC differs between its versions.
check "a stage keeps its date" test "$(git -C "$SCRATCH/stack" log -1 --format=%ad --date=raw "$tip~1")" = "1767323045 +0000"
check "a stage changes what it changed before" test "$(git -C "$SCRATCH/stack" diff --name-only "$tip~1" "$tip")" = app/main.c
check "the chain as written is still a chain" bash -c "cd '$SCRATCH/stack' && MAP_ONLY=1 bash '$TOOLS/sweep.sh' '$tip'"

# ---- from wip/next -----------------------------------------------------------
git -C "$SCRATCH/stack" push -q origin "$tip:refs/heads/wip/next"
check "next.sh runs from wip/next" run_next "$NEW_SHA" "$NEW_ZEPHYR" 4.6.0
check "the chain came from wip/next" test "$(value source)" = origin/wip/next
check "a chain already at both pins is not written again" test "$(value tip)" = "$tip"

check "next.sh moves SolidSyslog alone" run_next "$NEWER_SHA" "$NEW_ZEPHYR" 4.6.0
moved="$(value tip)"
check "the Baseline is the same commit where only SolidSyslog moved" test "$(git -C "$SCRATCH/stack" rev-parse "$moved~2")" = "$(git -C "$SCRATCH/stack" rev-parse "$tip~2")"
check "the stages pin the newer commit" says "$moved~1" west.yml "revision: $NEWER_SHA # a commit"
check "the README follows it" says "$moved" README.md "pins SolidSyslog at $NEWER_SHA."

# ---- as a release ------------------------------------------------------------
check "next.sh writes a release's chain" env PIN_LABEL=v0.2.0 BRANCH=release/0.2.0 STAGES_FROM="$tip" \
    bash -c "cd '$SCRATCH/stack' && bash '$TOOLS/next.sh' $NEWER_SHA $NEW_ZEPHYR 4.6.0 > '$SCRATCH/out'"
released="$(value tip)"
check "a release's pin is labelled with its tag" says "$released" west.yml "revision: $NEWER_SHA # v0.2.0"
check "a release's README names its branch" says "$released~2" README.md "--mr release/0.2.0"
check "a release's README no longer names wip/next" lacks "$released" README.md "wip/next"

# ---- what it refuses ---------------------------------------------------------
check "a library commit that is not a full SHA is refused" refuses 2222222 "$NEW_ZEPHYR" 4.6.0
check "a Zephyr commit that is not a full SHA is refused" refuses "$NEW_SHA" bbbbbbb 4.6.0
check "a Zephyr release that is not one is refused" refuses "$NEW_SHA" "$NEW_ZEPHYR" latest

amend() { # amend <commit-ish> <new message>, printing the commit
    git -C "$SCRATCH/stack" commit-tree "$1^{tree}" -p "$(git -C "$SCRATCH/stack" rev-parse "$1~")" -m "$2"
}
untitled="$(amend "$tip" "feat: keep records")"
check "a commit that names no stage is refused" env STAGES_FROM="$untitled" bash -c "! (cd '$SCRATCH/stack' && bash '$TOOLS/next.sh' $NEW_SHA $NEW_ZEPHYR 4.6.0)"
twice="$(amend "$tip" "feat: keep records

Stage: send")"
check "two commits that name one stage are refused" env STAGES_FROM="$twice" bash -c "! (cd '$SCRATCH/stack' && bash '$TOOLS/next.sh' $NEW_SHA $NEW_ZEPHYR 4.6.0)"
check "a Baseline that names SolidSyslog is refused" env STAGES_FROM="$(git -C "$SCRATCH/stack" commit-tree "$tip^{tree}" -m "Baseline: with SolidSyslog

Stage: baseline")" bash -c "! (cd '$SCRATCH/stack' && bash '$TOOLS/next.sh' $NEW_SHA $NEW_ZEPHYR 4.6.0)"

echo
if [ "$failures" -eq 0 ]; then echo "all passed"; else echo "$failures failed"; fi
[ "$failures" -eq 0 ]
