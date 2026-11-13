#!/usr/bin/env bash
# Decides which plugins CI has to build. Prints two GitHub Actions outputs:
#   matrix={"plugin":["Seed","Sane"]}
#   any=true|false
#
# Usage: changed-plugins.sh [changed | all | "Name Name ..."]
#
# "changed" compares the checked-out commit with each plugin's newest release tag
# (<Name>-build-N, created by publish.sh). A plugin is built when
#   - it has never been released, or
#   - something changed since that tag in plugins/<Name>/, in the top-level build files, or in
#     shared/ (only if the plugin's CMakeLists.txt links `pvst_shared`).
# Docs and *.md files never count. Comparing with the tag (not with "the previous push") means
# a failed or cancelled build is retried automatically on the next push.
set -euo pipefail

request="${1:-changed}"
cd "$(git rev-parse --show-toplevel)"

# Changes to these rebuild every plugin.
global_paths=(CMakeLists.txt .github/workflows .github/scripts)

selected=()
for dir in plugins/*/; do
    name="$(basename "$dir")"
    [ -f "$dir/CMakeLists.txt" ] || continue

    build=false
    reason=""
    case "$request" in
        changed)
            last="$(git tag --list "${name}-build-*" --sort=-v:refname | head -n 1)"
            if [ -z "$last" ]; then
                build=true; reason="never released"
            else
                paths=("plugins/$name" "${global_paths[@]}")
                if grep -q 'pvst_shared' "$dir/CMakeLists.txt"; then
                    paths+=(shared)
                fi
                changed="$(git diff --name-only "$last" HEAD -- "${paths[@]}" | grep -v '\.md$' || true)"
                if [ -n "$changed" ]; then
                    build=true; reason="changed since $last: $(echo "$changed" | head -n 3 | tr '\n' ' ')"
                else
                    reason="unchanged since $last"
                fi
            fi
            ;;
        all)
            build=true; reason="requested (all)"
            ;;
        *)
            for want in $request; do
                if [ "$want" = "$name" ]; then build=true; reason="requested"; fi
            done
            [ "$build" = true ] || reason="not requested"
            ;;
    esac

    echo "$name: $([ "$build" = true ] && echo BUILD || echo skip) ($reason)" >&2
    if [ "$build" = true ]; then selected+=("\"$name\""); fi
done

list="$(IFS=,; echo "${selected[*]:-}")"
echo "matrix={\"plugin\":[${list}]}"
if [ "${#selected[@]}" -gt 0 ]; then echo "any=true"; else echo "any=false"; fi
