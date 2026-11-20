#!/usr/bin/env bash
set -euo pipefail

case "$GITHUB_REF_NAME" in
    main) tag=dev ;;
    test) tag=dev-test ;;
    *) echo "Release branch must be main or test" >&2; exit 1 ;;
esac

current_head() {
    gh api "repos/$GH_REPO/git/ref/heads/$GITHUB_REF_NAME" --jq .object.sha
}

if [[ "$(current_head)" != "$GITHUB_SHA" ]]; then
    echo "A newer commit is on $GITHUB_REF_NAME. Keeping the current prerelease."
    exit 0
fi

workspace="$(mktemp -d)"
trap 'rm -rf "$workspace"' EXIT
suffix="$GITHUB_SHA-$GITHUB_RUN_ID-$GITHUB_RUN_ATTEMPT"
notes="$workspace/notes.md"
{
    echo '<!-- unigram-dev-release -->'
    echo "Source [$GITHUB_SHA]($GITHUB_SERVER_URL/$GH_REPO/commit/$GITHUB_SHA)"
    echo
    echo "[Build and package checks]($GITHUB_SERVER_URL/$GH_REPO/actions/runs/$GITHUB_RUN_ID)"
    echo
    if [[ "$tag" == dev-test ]]; then
        echo 'Test prerelease for the test branch.'
        echo
    fi
} > "$notes"

assets=()
for source in "$@"; do
    if [[ ! -s "$source" ]]; then
        echo "Missing build package $source" >&2
        exit 1
    fi
    file="$(basename "$source")"
    name="${file%%.*}-$suffix.${file#*.}"
    cp "$source" "$workspace/$name"
    assets+=("$workspace/$name")
    echo "- [$file]($GITHUB_SERVER_URL/$GH_REPO/releases/download/$tag/$name)" >> "$notes"
done
if ((${#assets[@]} == 0)); then
    exit 1
fi
(
    cd "$workspace"
    sha256sum -- Unigram-* > "SHA256SUMS-$suffix.txt"
)
assets+=("$workspace/SHA256SUMS-$suffix.txt")
echo "- [SHA-256 checksums]($GITHUB_SERVER_URL/$GH_REPO/releases/download/$tag/SHA256SUMS-$suffix.txt)" >> "$notes"

endpoint="repos/$GH_REPO/releases/tags/$tag"
if gh api "$endpoint" >"$workspace/release.json" 2>"$workspace/error"; then
    jq -e '.prerelease and (.immutable != true) and (.body | contains("<!-- unigram-dev-release -->"))' \
        "$workspace/release.json" >/dev/null
    old_tag="$(gh api "repos/$GH_REPO/git/ref/tags/$tag" --jq '.object | select(.type=="commit") | .sha')"
    test -n "$old_tag"
    gh release upload "$tag" "${assets[@]}"
    gh api --method PATCH "repos/$GH_REPO/git/refs/tags/$tag" \
        -f sha="$GITHUB_SHA" -F force=true --silent
    if ! gh release edit "$tag" --prerelease --latest=false --notes-file "$notes"; then
        gh api --method PATCH "repos/$GH_REPO/git/refs/tags/$tag" -f sha="$old_tag" -F force=true --silent
        exit 1
    fi
    jq -r '.assets[].name' "$workspace/release.json" | while IFS= read -r old_name; do
        if [[ "$old_name" =~ ^(Unigram[-A-Za-z0-9_]*|SHA256SUMS)-[0-9a-f]{40}-[0-9]+-[0-9]+\.(apk|zip|tar\.xz|flatpak|txt)$ ]]; then
            gh release delete-asset "$tag" "$old_name" --yes
        fi
    done
elif grep -q 'HTTP 404' "$workspace/error"; then
    gh release create "$tag" "${assets[@]}" --target "$GITHUB_SHA" \
        --title "Unigram $tag" --notes-file "$notes" --prerelease --latest=false
else
    cat "$workspace/error" >&2
    exit 1
fi
