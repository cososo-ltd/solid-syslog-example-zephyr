#!/usr/bin/env bash
# Build and run each stage of a chain, inside the Zephyr image. scripts/sweep.sh
# starts it, and says what a sweep is.
#
#   scripts/sweep-stages.sh <chain.git> <out-dir>
#
# <out-dir>/stages.in names the stages, a line each of index, slug and commit,
# all reachable from the last. <chain.git> is the repository that holds them.
#
# One west workspace serves every stage, made as the README's steps make it.
# Each stage in turn is checked out as its manifest repository, and the
# workspace is updated to what that stage's west.yml names, so a stage builds
# against the Zephyr and the SolidSyslog it pins. The commands that build and
# run a stage are the ones its own Twister workflow runs.
#
# Writes <out-dir>/stages.csv and tools.txt, and for each stage
# reports/NN-<slug>.log and, under reports/NN-<slug>/, twister's two reports,
# the manifest with every project resolved to a commit, and Zephyr's hardening
# report on the build that was run.
# PIN=<sha> builds every stage that names SolidSyslog against that commit.
# Exits non-zero if any stage fails.
set -uo pipefail

CHAIN="${1:?usage: scripts/sweep-stages.sh <chain.git> <out-dir>}"
OUT="${2:?usage: scripts/sweep-stages.sh <chain.git> <out-dir>}"
WORKSPACE="${WORKSPACE:-/sweep}"
NAME=solid-syslog-example-zephyr
REPO="$WORKSPACE/$NAME"
BUILD="$WORKSPACE/build"
# The address QEMU's user-mode network gives the machine it runs on, where the
# stage's check answers SNTP, in place of a server a runner may not reach.
SNTP='-DCONFIG_NET_CONFIG_SNTP_INIT_SERVER="10.0.2.2:12300"'

fail() { echo "sweep-stages: $*" >&2; exit 1; }
step() { echo; echo ">>> $*"; }

# The image points west at the workspace it carries. The stages build in their
# own, which west finds from the directory it is run in.
unset ZEPHYR_BASE

[ -f "$OUT/stages.in" ] || fail "$OUT/stages.in does not name the stages"
last="$(awk 'END { print $3 }' "$OUT/stages.in")"
total="$(wc -l < "$OUT/stages.in")"

mkdir -p "$WORKSPACE" "$OUT/reports" || fail "cannot make $WORKSPACE"
git init -q "$REPO" || fail "cannot make $REPO"
# The chain's tip may be a commit no branch names, which protocol v2 serves.
git -C "$REPO" -c protocol.version=2 fetch -q "$CHAIN" "$last" || fail "cannot fetch $last from $CHAIN"

{
    # shellcheck source=/dev/null
    echo "image: $(. /etc/os-release && echo "$PRETTY_NAME")"
    echo "zephyr sdk: $(tr -d '[:space:]' < "${ZEPHYR_SDK_INSTALL_DIR:-/nowhere}/sdk_version" 2>/dev/null || echo unknown)"
    for tool in west cmake ninja dtc "${ZEPHYR_SDK_INSTALL_DIR:-}/gnu/arm-zephyr-eabi/bin/arm-zephyr-eabi-gcc" gcc qemu-system-arm python3 git; do
        printf '%s: %s\n' "$(basename "$tool")" "$("$tool" --version 2>&1 | sed -n 1p)"
    done
} > "$OUT/tools.txt"

# One stage, from a clean checkout to its checks. Stops at the first step that
# fails.
run_stage() { # run_stage <commit> <reports-dir>
    local commit="$1" reports="$2"
    set -e
    cd "$WORKSPACE"

    step "check out $(git -C "$REPO" log -1 --format='%h %s' "$commit")"
    git -C "$REPO" checkout -q --detach --force "$commit"
    git -C "$REPO" clean -q -f -d -x
    if [ -n "${PIN:-}" ] && grep -Eq '^[[:space:]]*-[[:space:]]+name:[[:space:]]+solid-syslog$' "$REPO/west.yml"; then
        step "pin SolidSyslog at $PIN"
        awk -v pin="$PIN" '
            /^[[:space:]]*-[[:space:]]+name:/ { name = $NF }
            /^[[:space:]]*revision:/ && name == "solid-syslog" { sub(/revision:.*/, "revision: " pin) }
            { print }' "$REPO/west.yml" > "$WORKSPACE/west.yml.pinned"
        cp "$WORKSPACE/west.yml.pinned" "$REPO/west.yml"
    fi

    step "west update"
    [ -d "$WORKSPACE/.west" ] || west init -l "$REPO"
    west update --narrow -o=--depth=1
    # The README's "west packages pip --install" also brings what Zephyr's own
    # compliance checks use, and one of those packages builds from source against
    # Python's headers, which the image does not hold. These are the rest.
    pip install -q --no-cache-dir \
        -r zephyr/scripts/requirements-base.txt -r zephyr/scripts/requirements-build-test.txt \
        -r zephyr/scripts/requirements-run-test.txt -r zephyr/scripts/requirements-extras.txt

    step "make the certificates"
    python3 "$REPO/certificates/make_certificates.py"

    step "twister"
    west twister -T "$NAME/app" -p mps2/an385 -p nucleo_f767zi --inline-logs --outdir "$WORKSPACE/twister-out"

    step "check under QEMU"
    west build -p always -b mps2/an385 -d "$BUILD" "$NAME/app" -- "$SNTP"
    python3 "$REPO/scripts/check_under_qemu.py" "$BUILD"

    step "the hardening report"
    west build -d "$BUILD" -t hardenconfig > "$reports/hardenconfig.txt"
    cat "$reports/hardenconfig.txt"

    step "the resolved manifest"
    west manifest --freeze > "$reports/west.yml"
    cat "$reports/west.yml"
}

echo "index,slug,commit,verdict" > "$OUT/stages.csv"
failed=0
while read -r k slug commit; do
    name="$(printf '%02d-%s' "$k" "$slug")"
    echo "=== [$((k + 1))/$total] $slug  $(git -C "$REPO" log -1 --format='%h %s' "$commit")"
    mkdir -p "$OUT/reports/$name"
    # Before the stage, so one that stops short of twister is not given the
    # reports of the stage before it.
    rm -rf "$WORKSPACE/twister-out"
    # Not on the left of ||, where the stage's set -e would not stop it. The
    # stage reads nothing, so it cannot take the stages still to come.
    (run_stage "$commit" "$OUT/reports/$name") < /dev/null > "$OUT/reports/$name.log" 2>&1
    rc=$?
    for report in twister.json twister.xml; do
        [ ! -f "$WORKSPACE/twister-out/$report" ] || cp "$WORKSPACE/twister-out/$report" "$OUT/reports/$name/"
    done
    if [ "$rc" -eq 0 ]; then
        verdict=PASS
    else
        verdict="FAIL (exit $rc at '$(sed -n 's/^>>> //p' "$OUT/reports/$name.log" | tail -1)'; see reports/$name.log)"
        failed=$((failed + 1))
        tail -40 "$OUT/reports/$name.log"
    fi
    echo "$k,$slug,$commit,\"$verdict\"" >> "$OUT/stages.csv"
    echo "    $verdict"
done < "$OUT/stages.in"

# Whoever started the container owns what is left for them.
chmod -R a+rwX "$OUT" 2>/dev/null || true

[ "$failed" -eq 0 ] || fail "$failed of $total stages failed"
