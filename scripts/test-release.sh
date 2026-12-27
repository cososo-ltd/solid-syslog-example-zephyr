#!/usr/bin/env bash
# Tests scripts/release.sh and scripts/readme-row.sh against a scratch chain on
# wip/next and a scratch SolidSyslog. The sweep is a stand-in that needs no
# Docker: it gives every stage the verdict in VERDICT.
#
#   scripts/test-release.sh
set -uo pipefail

TOOLS="$(cd "$(dirname "$0")" && pwd)"
SCRATCH="$(mktemp -d)"
trap 'rm -rf "$SCRATCH"' EXIT
export GIT_AUTHOR_NAME=Test GIT_AUTHOR_EMAIL=test@example.invalid
export GIT_COMMITTER_NAME=Test GIT_COMMITTER_EMAIL=test@example.invalid

ZEPHYR=bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb
STACK_URL=https://github.com/cososo-ltd/solid-syslog-example-zephyr/tree/release
IMAGE="ghcr.io/cososo-ltd/zephyr@sha256:$(printf 'c%.0s' {1..64})"
export IMAGE

cat > "$SCRATCH/sweep.sh" <<SWEEP
#!/usr/bin/env bash
mkdir -p "\$2/reports"
echo "index,slug,commit,verdict" > "\$2/stages.csv"
MAP_ONLY=1 bash "$TOOLS/sweep.sh" "\$1" | while read -r k slug commit _; do
    echo "\$k,\$slug,\$commit,\"\${VERDICT:-PASS}\"" >> "\$2/stages.csv"
    echo "built \$slug" > "\$2/reports/\$(printf '%02d' "\$k")-\$slug.log"
done
[ "\${VERDICT:-PASS}" = PASS ]
SWEEP
export SWEEP="$SCRATCH/sweep.sh"

failures=0
check() { # check <what> <command...>
    if "${@:2}" >/dev/null 2>&1; then echo "ok    $1"; else echo "FAIL  $1"; failures=$((failures + 1)); fi
}
value() { sed -n "s/^$1=//p" "$SCRATCH/out"; }
release() { # release <version> <tag-sha>, leaving its exit status in $SCRATCH/rc
    rm -rf "$SCRATCH/made"
    (cd "$SCRATCH/stack" && git fetch -q --prune --tags origin && bash "$TOOLS/release.sh" "$1" "$2" "$ZEPHYR" 4.6.0 "$SCRATCH/library" "$SCRATCH/made") > "$SCRATCH/out" 2> "$SCRATCH/err"
    echo $? > "$SCRATCH/rc"
}
exited() { [ "$(cat "$SCRATCH/rc")" -eq "$1" ]; }
printed() { grep -Fxq -- "$1" "$SCRATCH/out"; }
at() { git -C "$SCRATCH/stack" show "$1:$2"; }
says() { at "$1" "$2" | grep -Fq -- "$3"; }

# ---- a scratch SolidSyslog, tagged, whose documentation links the release ----
git init -q "$SCRATCH/library" && cd "$SCRATCH/library" || exit 1
mkdir docs
echo "The example is at $STACK_URL/0.2.0." > docs/setup.md
git add -A && git commit -q -m "docs: link the example"
git tag v0.2.0
TAG="$(git rev-parse HEAD)"
echo "more" >> docs/setup.md
git commit -q -am "docs: more"
LATER="$(git rev-parse HEAD)"

# ---- the scratch chain on wip/next, and main -----------------------------------
git init -q --bare "$SCRATCH/origin.git"
git init -q "$SCRATCH/seed" && cd "$SCRATCH/seed" || exit 1
cat > README.md <<'EOF'
# The example

## Releases

| Branch | SolidSyslog | Pinned at | Zephyr |
|---|---|---|---|

Text after the table.
EOF
git add -A && git commit -q -m "docs: main"
git branch -M main
git remote add origin "$SCRATCH/origin.git"
git push -q origin main

git switch -q --orphan chain
mkdir -p app
cat > west.yml <<EOF
manifest:
  projects:
    - name: zephyr
      revision: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa # v4.5.1
  self:
    path: example
EOF
printf 'west init -m https://example.invalid/example --mr wip/next\n' > README.md
echo "int main(void) { return 0; }" > app/main.c
git add -A && git commit -q -m "Baseline: an application

Stage: baseline"
sed -i "s|  self:|    - name: solid-syslog\n      revision: 1111111111111111111111111111111111111111 # a commit on SolidSyslog's main\n  self:|" west.yml
echo "/* logs */" >> app/main.c
git add -A && git commit -q -m "feat: send records

Stage: send"
git push -q origin chain:wip/next
git clone -q "$SCRATCH/origin.git" "$SCRATCH/stack" 2>/dev/null
cd "$SCRATCH" || exit 1
next="$(git -C "$SCRATCH/stack" rev-parse origin/wip/next)"

# ---- a release ---------------------------------------------------------------
release 0.2.0 "$TAG"
tip="$(value tip)"
check "a release is built" exited 0
check "it names two stages" printed "stages=2"
check "the tip is the evidence commit, on the two stages" test "$(git -C "$SCRATCH/stack" rev-list --count "$tip")" -eq 3
check "the evidence commit holds only evidence" test -z "$(git -C "$SCRATCH/stack" diff --name-only "$tip~" "$tip" | grep -v '^evidence/')"
check "the evidence holds the verdicts" says "$tip" evidence/stages.csv ',send,'
check "the evidence holds each stage's log" says "$tip" evidence/reports/01-send.log "built send"
check "the verdicts are of the release's own commits" says "$tip" evidence/stages.csv "$(git -C "$SCRATCH/stack" rev-parse "$tip~")"
check "the evidence commit names the image" test "$(git -C "$SCRATCH/stack" log -1 --format=%B "$tip" | grep -c "^$IMAGE\$")" -eq 1
check "the stages pin SolidSyslog at the tag, by its name" says "$tip~" west.yml "revision: $TAG # v0.2.0"
check "the stages pin Zephyr" says "$tip~2" west.yml "revision: $ZEPHYR # v4.6.0"
check "the README names the release branch" says "$tip~2" README.md "--mr release/0.2.0"
check "wip/next is left where it was" test "$(git -C "$SCRATCH/stack" rev-parse origin/wip/next)" = "$next"
check "the description names both pins" grep -q "Zephyr 4.6.0.*v0.2.0.*${TAG:0:8}.*${ZEPHYR:0:8}" "$SCRATCH/made/notes.md"
check "main's README gains the row" grep -Fxq "| [\`release/0.2.0\`]($STACK_URL/0.2.0) | 0.2.0 | \`${TAG:0:7}\` (\`v0.2.0\`) | 4.6.0 |" "$SCRATCH/made/README.md"
check "the row follows the table's heading" test "$(grep -n 'release/0.2.0' "$SCRATCH/made/README.md" | cut -d: -f1)" -eq 7
check "the text after the table is kept" grep -Fxq "Text after the table." "$SCRATCH/made/README.md"

cp "$SCRATCH/made/README.md" "$SCRATCH/readme"
bash "$TOOLS/readme-row.sh" "$SCRATCH/readme" 0.3.0 "$LATER" 4.7.0
check "a second row follows the first" test "$(grep -n 'release/0.3.0' "$SCRATCH/readme" | cut -d: -f1)" -eq 8
cp "$SCRATCH/readme" "$SCRATCH/readme.was"
bash "$TOOLS/readme-row.sh" "$SCRATCH/readme" 0.3.0 "$LATER" 4.7.0
check "a row already there is not added again" cmp -s "$SCRATCH/readme" "$SCRATCH/readme.was"

# ---- what refuses a release --------------------------------------------------
release 0.2.0 "$LATER"
check "a commit that is not the tag's is refused" printed "refused=tag"
check "a refusal exits 2" exited 2
check "a refusal builds nothing" test ! -e "$SCRATCH/made/sweep-out"

release 0.3.0 "$LATER"
check "a version with no tag is refused" printed "refused=tag"
check "documentation that links another release is refused" printed "refused=links"

VERDICT="FAIL (exit 1)" release 0.2.0 "$TAG"
check "a stage that fails is refused" printed "refused=stages"
check "a failed stage exits 2" exited 2
check "a failed stage names no tip" test -z "$(value tip)"

git -C "$SCRATCH/stack" push -q origin "$tip:refs/heads/release/0.2.0"
release 0.2.0 "$TAG"
check "a release branch already there is refused" printed "refused=exists"
git -C "$SCRATCH/stack" push -q origin :refs/heads/release/0.2.0
git -C "$SCRATCH/stack" tag v0.2.0 "$tip"
release 0.2.0 "$TAG"
check "a release tag already there is refused" printed "refused=exists"
git -C "$SCRATCH/stack" tag -d v0.2.0 > /dev/null

# ---- a dry run ---------------------------------------------------------------
DRY_RUN=1 release 0.3.0 "$LATER"
check "a dry run says what would refuse it" printed "would-refuse=tag"
check "a dry run says each reason" printed "would-refuse=links"
check "a dry run builds the branch anyway" test -n "$(value tip)"
check "a dry run exits 0" exited 0
check "a dry run takes any commit as the tag's" says "$(value tip)~" west.yml "revision: $LATER # v0.3.0"

DRY_RUN=1 VERDICT="FAIL (exit 1)" release 0.2.0 "$TAG"
check "a dry run with a failed stage says so" printed "would-refuse=stages"
check "a dry run with a failed stage still builds the branch" test -n "$(value tip)"

echo
if [ "$failures" -eq 0 ]; then echo "all passed"; else echo "$failures failed"; fi
[ "$failures" -eq 0 ]
