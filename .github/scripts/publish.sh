#!/usr/bin/env bash
# Publishes freshly built plugins. Called by .github/workflows/build.yml on main.
#
# Usage: publish.sh <artifacts-dir>      (needs GH_TOKEN, GH_REPO, BUILD, GITHUB_SHA)
#   <artifacts-dir>/<Name>-Windows/      one folder per plugin that was built in this run
#
# For every plugin folder it
#   1. zips it as <Name>-Windows.zip,
#   2. replaces that file on the rolling release "latest-builds" (the one page the user
#      downloads from: always the newest zip of every plugin, side by side),
#   3. creates the release <Name>-build-N with the same zip (history). Its tag is also the
#      "last published" marker changed-plugins.sh compares against, so this step comes last:
#      if anything above fails, the plugin is simply rebuilt next time.
# Finally the notes of "latest-builds" are rewritten to list which build each zip is.
set -euo pipefail

artifacts="${1:?artifacts dir}"
rolling="latest-builds"
work="$(mktemp -d)"

if ! gh release view "$rolling" > /dev/null 2>&1; then
    gh release create "$rolling" --target "$GITHUB_SHA" \
        --title "Latest build of every plugin" --notes "First build is being published..."
fi

shopt -s nullglob
for dir in "$artifacts"/*-Windows/; do
    name="$(basename "$dir")"; name="${name%-Windows}"
    zip="$work/${name}-Windows.zip"
    label="$(cat "$dir/BUILD.txt" 2> /dev/null || echo "$name build $BUILD")"
    title="${label%% (commit*}"          # "Seed v0.7.0 build 12"

    (cd "$dir" && zip -q -r "$zip" .)

    gh release upload "$rolling" "$zip" --clobber

    gh release create "${name}-build-${BUILD}" "$zip" --target "$GITHUB_SHA" --latest=false \
        --title "$title" \
        --notes "Automatic build of **${name}** from commit ${GITHUB_SHA}.
Download \`${name}-Windows.zip\` below, then follow HOW_TO_INSTALL.md inside it.
The newest build of every plugin is always at https://github.com/${GH_REPO}/releases/latest"
    echo "Published $title"
done

# ---- Rewrite the notes of the rolling release: which build is each zip? -----------------
releases="$(gh release list --limit 1000 --json tagName,name,publishedAt)"
{
    echo "The newest build of each plugin. **Download only the zip of the plugin you want**, unzip it and follow HOW_TO_INSTALL.md inside."
    echo
    echo "| Plugin | Download | Newest build | Published |"
    echo "|---|---|---|---|"
    for asset in $(gh release view "$rolling" --json assets --jq '.assets[].name' | sort); do
        name="${asset%-Windows.zip}"
        row="$(echo "$releases" | jq -r --arg p "${name}-build-" \
            '[.[] | select(.tagName | startswith($p))] | sort_by(.publishedAt) | last
             | if . == null then "? | ?" else "\(.name) | \(.publishedAt[0:10])" end')"
        echo "| **${name}** | [${asset}](https://github.com/${GH_REPO}/releases/download/${rolling}/${asset}) | ${row} |"
    done
    echo
    echo "A zip only changes when that plugin (or code it shares) changed. Older builds: see the releases named \`<Plugin>-build-N\`."
} > "$work/notes.md"

# Keep the rolling release's tag on the newest commit and mark it as the repo's "Latest".
gh api -X PATCH "repos/${GH_REPO}/git/refs/tags/${rolling}" -f sha="$GITHUB_SHA" -F force=true > /dev/null
gh release edit "$rolling" --notes-file "$work/notes.md" --latest
