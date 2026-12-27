#!/usr/bin/env bash
# What the chain is pinned at for a SolidSyslog commit.
#
#   scripts/pins.sh <library-sha>
#
# SolidSyslog's CI builds its Zephyr targets in one container image, which holds
# a west workspace at one Zephyr commit. That image is where a sweep runs the
# stages, and that Zephyr commit is the one the chain's manifests pin, so the
# example is built against the Zephyr the library was tested with.
#
# Prints
#   image=<the image SolidSyslog's ci.yml pins at <library-sha>, by digest>
#   zephyr=<the commit the image's Zephyr is at>
#   zephyr_version=<the release that commit is>
#
# LIBRARY=<a clone of solid-syslog holding the commit> reads ci.yml from it, in
# place of fetching the file. IMAGE=<ref> is taken as the image, and ci.yml is
# not read. The image is pulled if it is not here. Any failure exits 1.
set -euo pipefail

SHA="${1:?usage: scripts/pins.sh <library-sha>}"
ZEPHYR_IMAGE='ghcr\.io/cososo-ltd/zephyr'
RAW="https://raw.githubusercontent.com/cososo-ltd/solid-syslog"
CI=.github/workflows/ci.yml

fail() { echo "pins: $*" >&2; exit 1; }

[[ "$SHA" =~ ^[0-9a-f]{40}$ ]] || fail "'$SHA' is not a full commit SHA"

image="${IMAGE:-}"
if [ -z "$image" ]; then
    if [ -n "${LIBRARY:-}" ]; then
        ci="$(git -C "$LIBRARY" show "$SHA:$CI")" || fail "$LIBRARY does not hold $CI at $SHA"
    else
        ci="$(curl -fsSL "$RAW/$SHA/$CI")" || fail "cannot fetch SolidSyslog's $CI at $SHA"
    fi
    image="$(echo "$ci" | grep -Eo "$ZEPHYR_IMAGE@sha256:[0-9a-f]{64}" | sort -u || true)"
    [ "$(echo "$image" | grep -c .)" -eq 1 ] || fail "SolidSyslog's $CI at $SHA pins the Zephyr image as: ${image:-nothing}"
fi

# MSYS_NO_PATHCONV keeps Git Bash from rewriting the paths inside the container.
workspace="$(MSYS_NO_PATHCONV=1 docker run --rm --entrypoint bash "$image" -c '
    set -e
    git -C "$ZEPHYR_BASE" rev-parse HEAD
    field() { sed -n "s/^$1 *= *//p" "$ZEPHYR_BASE/VERSION" | tr -d "[:space:]"; }
    release="$(field VERSION_MAJOR).$(field VERSION_MINOR).$(field PATCHLEVEL)"
    extra="$(field EXTRAVERSION)"
    echo "$release${extra:+-$extra}"')" || fail "cannot read the Zephyr workspace of $image"
zephyr="$(echo "$workspace" | sed -n 1p)"
release="$(echo "$workspace" | sed -n 2p)"
[[ "$zephyr" =~ ^[0-9a-f]{40}$ ]] || fail "$image says its Zephyr is at '$zephyr'"
[[ "$release" =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9A-Za-z.]+)?$ ]] || fail "$image says its Zephyr is release '$release'"

printf 'image=%s\nzephyr=%s\nzephyr_version=%s\n' "$image" "$zephyr" "$release"
