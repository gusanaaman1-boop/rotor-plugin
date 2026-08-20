#!/usr/bin/env bash
#
# Downloads the Windows binaries from the last GREEN CI run into build-win-ci/.
#
# There is no Windows compiler on this Mac. GitHub Actions builds ROTOR with
# Visual Studio 2022, runs all 220 engine checks with MSVC, installs and
# uninstalls the result on real Windows, and only then packs the installer.
#
#   packaging/fetch-windows-ci.sh
#
# Then make-packages.sh folds them into the Windows delivery zip.

set -euo pipefail

cd "$(dirname "$0")/.."
ROOT="$PWD"
OUT="$ROOT/build-win-ci"

# The LAST SUCCESSFUL run, not the last run.
RUN=$(gh run list --workflow=windows.yml --status=success --limit 1 \
        --json databaseId,headSha,createdAt \
        --jq '.[0] | "\(.databaseId) \(.headSha) \(.createdAt)"')
[ -n "$RUN" ] || { echo "no successful Windows run to download from"; exit 1; }

RUN_ID=${RUN%% *}
REST=${RUN#* }
SHA=${REST%% *}
WHEN=${REST#* }

echo "run     $RUN_ID"
echo "commit  ${SHA:0:9}"
echo "built   $WHEN"

# The delivery's two halves must be built from the same inputs. Compare only
# what actually ends up in the Windows half, so a docs edit does not force a
# pointless rebuild.
HEAD_SHA=$(git rev-parse HEAD)
INPUTS=(Source CMakeLists.txt
        packaging/ROTOR.iss packaging/INFO-BEFORE.txt
        .github/workflows/windows.yml
        docs/DESIGN.md)

if [ "$SHA" != "$HEAD_SHA" ]; then
    if git diff --quiet "$SHA" "$HEAD_SHA" -- "${INPUTS[@]}" 2>/dev/null; then
        echo "note    CI built ${SHA:0:9}, HEAD is ${HEAD_SHA:0:9} - but nothing that"
        echo "        reaches the Windows half differs. Using it."
    else
        echo
        echo "REFUSING: the green run built different Windows inputs than HEAD."
        git diff --stat "$SHA" "$HEAD_SHA" -- "${INPUTS[@]}" || true
        echo "Push, run the Windows workflow again, then retry."
        exit 1
    fi
fi

rm -rf "$OUT"
mkdir -p "$OUT"
gh run download "$RUN_ID" --dir "$OUT"

echo
find "$OUT" -type f | sed "s|$OUT/|  |"
echo
echo "fetched. Now run packaging/make-packages.sh"
