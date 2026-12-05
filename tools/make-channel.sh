#!/usr/bin/env bash
# Publish a copy of the web app from a git ref into a sub-folder of this repo (e.g. beta/ or stable/), so it runs at
# https://matthettich.github.io/thunder-plus/<dir>/ next to the main app without touching it.
#
#   tools/make-channel.sh <ref> <dir> <cache-prefix> [label]
#   tools/make-channel.sh origin/beta beta thunderbeta- "beta"
#
# What it does (the same steps used by hand for stable/ at build 338):
#   - git archive of <ref>, without sounds/ (the copy reads ../sounds/), electron/, tests/, tools/, docs/, stable/, beta/, io/ (the native helper's sources: the page never loads them; audit R-3)
#     and the repo's own notes;
#   - sounds/ paths in index.html and sw.js point one folder up;
#   - the service worker's cache is renamed <cache-prefix>… and only clears its own old caches, so the main app's
#     cache and this copy's never delete each other;
#   - the page title gets "(label)" so it is clear which copy is open.
# Guards (audit R-1): refuses unless <ref> is a real commit here; EXPECT_SHA=<sha> additionally pins the commit (the workflow
# passes the sha that triggered it). Writes <dir>/build.json {channel, ref, commit, build}.
# Saved songs and kits are shared with the main app (same site, same browser storage).
set -euo pipefail
REF=${1:?ref}; DIR=${2:?dir}; PREFIX=${3:?cache prefix}; LABEL=${4:-$DIR}
ROOT=$(git rev-parse --show-toplevel); cd "$ROOT"
case "$DIR" in beta|stable) ;; *) echo "only beta/ or stable/ (got '$DIR')"; exit 1 ;; esac

# PUBLISH GUARD (audit R-1): the stamp must name a real commit. The ref has to resolve to a commit object in THIS clone, and
# (for a branch ref like origin/beta) the stamped sha has to be reachable from it, so the published copy can be diffed,
# bisected and rebuilt. A rewritten or pruned branch fails here instead of publishing a copy nobody can reproduce.
FULL=$(git rev-parse --verify --quiet "$REF^{commit}") || { echo "refusing: '$REF' is not a commit in this clone"; exit 1; }
git cat-file -e "$FULL^{commit}" || { echo "refusing: commit $FULL is missing from the object store"; exit 1; }
git merge-base --is-ancestor "$FULL" "$REF" || { echo "refusing: $FULL is not an ancestor of $REF"; exit 1; }
[ -z "${EXPECT_SHA:-}" ] || [ "$FULL" = "$EXPECT_SHA" ] || { echo "refusing: $REF is $FULL, expected $EXPECT_SHA (the branch moved or was rewritten)"; exit 1; }
BUILD_N=$(git show "$FULL:index.html" | grep -m1 -oE 'const BUILD = [0-9]+' | grep -oE '[0-9]+$') || true
[ -n "$BUILD_N" ] || { echo "refusing: no 'const BUILD = N' in $REF:index.html"; exit 1; }

rm -rf "$DIR"; mkdir -p "$DIR"
git archive "$REF" | tar -x -C "$DIR" \
  --exclude='sounds' --exclude='electron' --exclude='tests' --exclude='tools' --exclude='docs' \
  --exclude='stable' --exclude='beta' --exclude='.github' --exclude='HANDOVER.md' --exclude='package.json' \
  --exclude='gs-tracker.png' --exclude='.gitignore' --exclude='io'
SHA=$(git rev-parse --short "$REF")

# ../sounds/
sed -i -E "s#(['\"\`])sounds/#\1../sounds/#g" "$DIR/index.html"
sed -i -E "s#'\./sounds/#'../sounds/#g" "$DIR/sw.js"
# cache name and its clean-up
sed -i -E "s#const CACHE = 'thunderplus-#const CACHE = '${PREFIX}#" "$DIR/sw.js"
sed -i -E "s#k\.startsWith\('thunderplus-'\)#k.startsWith('${PREFIX}')#" "$DIR/sw.js"
grep -q "const CACHE = '${PREFIX}" "$DIR/sw.js" || { echo "sw.js cache name not found"; exit 1; }
grep -q "startsWith('${PREFIX}')" "$DIR/sw.js" || { echo "sw.js clean-up filter not found"; exit 1; }
# title
sed -i -E "0,/<title>([^<]*)<\/title>/s##<title>\1 (${LABEL})</title>#" "$DIR/index.html"

cat > "$DIR/README.md" <<EOF
# Thunder Plus: ${LABEL} copy

Made by \`tools/make-channel.sh\` from \`${REF}\` (commit ${FULL}, build ${BUILD_N}; also in build.json). Do not edit files here: change the source branch and
publish again. Runs at https://matthettich.github.io/thunder-plus/${DIR}/ and shares saved songs and kits with the main app.
EOF
# the stamp the page and the owner can check: the full sha and the build number it was made from
printf '{"channel":"%s","ref":"%s","commit":"%s","build":%s}\n' "$DIR" "$REF" "$FULL" "$BUILD_N" > "$DIR/build.json"
# the copy's own BUILD must be the one the commit has (the sed steps above must not have eaten it)
grep -q "const BUILD = ${BUILD_N};" "$DIR/index.html" || { echo "refusing: $DIR/index.html does not carry BUILD $BUILD_N"; exit 1; }
echo "$DIR/ ← $REF ($SHA, build $BUILD_N)"
