#!/usr/bin/env bash
# Prints the version that follows <current> (MAJOR.MINOR.PATCH, as in the VERSION file).
#
#   next-version.sh <current> <patch | minor | major | none | auto>
#
# "none" keeps <current> (to publish a pre-release as final, or a second release candidate).
# "auto" reads the commits since the last tag v*, written as Conventional Commits:
#   a breaking change ("feat!: ..." or a "BREAKING CHANGE:" footer) -> major (minor while the major is 0),
#   a "feat: ..." -> minor, anything else -> patch.
set -euo pipefail

current=${1:?usage: next-version.sh <current> <patch|minor|major|none|auto>}
bump=${2:?usage: next-version.sh <current> <patch|minor|major|none|auto>}

if ! [[ $current =~ ^([0-9]+)\.([0-9]+)\.([0-9]+)$ ]]; then
    echo "VERSION must be MAJOR.MINOR.PATCH, not '$current'" >&2
    exit 1
fi
major=${BASH_REMATCH[1]}
minor=${BASH_REMATCH[2]}
patch=${BASH_REMATCH[3]}

if [ "$bump" = auto ]; then
    previous=$(git describe --tags --abbrev=0 --match 'v*' 2> /dev/null || true)
    range=${previous:+$previous..}HEAD
    subjects=$(git log --format=%s "$range")
    bodies=$(git log --format=%b "$range")
    if grep -qE '^[a-z]+(\([^)]*\))?!:' <<< "$subjects" || grep -q '^BREAKING CHANGE:' <<< "$bodies"; then
        if [ "$major" = 0 ]; then bump="minor"; else bump="major"; fi
    elif grep -qE '^feat(\([^)]*\))?:' <<< "$subjects"; then
        bump="minor"
    else
        bump="patch"
    fi
    echo "auto: $bump (commits since ${previous:-the first commit})" >&2
fi

case "$bump" in
    major) echo "$((major + 1)).0.0" ;;
    minor) echo "$major.$((minor + 1)).0" ;;
    patch) echo "$major.$minor.$((patch + 1))" ;;
    none) echo "$current" ;;
    *)
        echo "unknown bump '$bump' (patch, minor, major, none or auto)" >&2
        exit 1
        ;;
esac
