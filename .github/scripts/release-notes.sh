#!/usr/bin/env bash
# Prints the Markdown release notes of <tag>: the commits since the previous tag v*, grouped by Conventional Commit
# type, breaking changes first. Commits that follow no convention are listed under "Other changes".
#
#   release-notes.sh <tag>
set -euo pipefail

tag=${1:?usage: release-notes.sh <tag>}
previous=$(git describe --tags --abbrev=0 --match 'v*' "$tag^" 2> /dev/null || true)
range=${previous:+$previous..}$tag
log=$(git log --no-merges --format='%s%x1f%h%x1f%b%x1e' "$range")

section() { # section <title> <extended regex on the subject>
    local entries
    entries=$(awk -v RS='\x1e' -F '\x1f' -v pattern="$2" '
        { sub(/^\n+/, "") }
        $1 ~ pattern { printf "- %s (%s)\n", $1, $2 }' <<< "$log")
    if [ -n "$entries" ]; then
        printf '### %s\n\n%s\n\n' "$1" "$entries"
    fi
}

echo "## What's changed"
echo
breaking=$(awk -v RS='\x1e' -F '\x1f' '
    { sub(/^\n+/, "") }
    $1 ~ /^[a-z]+(\([^)]*\))?!:/ || $3 ~ /BREAKING CHANGE:/ { printf "- %s (%s)\n", $1, $2 }' <<< "$log")
if [ -n "$breaking" ]; then
    printf '### Breaking changes\n\n%s\n\n' "$breaking"
fi
section "New features" '^feat(\\([^)]*\\))?!?:'
section "Bug fixes" '^fix(\\([^)]*\\))?!?:'
section "Performance" '^perf(\\([^)]*\\))?!?:'
section "Refactoring" '^refactor(\\([^)]*\\))?!?:'
section "Tests" '^test(\\([^)]*\\))?!?:'
section "Documentation" '^docs(\\([^)]*\\))?!?:'
section "Build and CI" '^(build|ci|chore)(\\([^)]*\\))?!?:'
section "Other changes" '^([^a-z]|[a-z]+[^a-z(!:]|[a-z]+$)'

if [ -n "$previous" ] && [ -n "${GITHUB_REPOSITORY:-}" ]; then
    echo "**Full changelog**: https://github.com/$GITHUB_REPOSITORY/compare/$previous...$tag"
fi
