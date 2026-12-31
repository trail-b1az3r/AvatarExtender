#!/usr/bin/env bash
# Publishes the release of a version tag. Runs in GitHub Actions, after the build has passed.
set -euo pipefail
tag=$GITHUB_REF_NAME version=${GITHUB_REF_NAME#v} file=AvatarExtender-$BUILD.qmod

# Publishing by hand makes the tag too. That release stays as it is
if gh release view "$tag" > /dev/null 2>&1; then echo "::notice::$tag has a release already, so it is left alone"; exit 0; fi

if [ -z "$ARTIFACT" ]; then echo "::error::GitHub didn't store the build, mostly because storage is full. Free some and run this again"; exit 1; fi
gh api "repos/$GH_REPO/actions/artifacts/$ARTIFACT/zip" > "$file"
built=$(unzip -p "$file" mod.json | jq -r .version)
if [ "$built" != "$version" ]; then echo "::error::The build is version $built, not $version"; exit 1; fi

notes=$(awk -v version="$version" '/^## /{ on = $2 == version; next } on' CHANGELOG.md)
more=()
if [ -z "${notes//[[:space:]]/}" ]; then echo "::warning::CHANGELOG.md says nothing about $version, so GitHub lists the changes"; notes=; more=(--generate-notes); fi
printf 'For Beat Saber 1.47.0 on Quest, with the CustomAvatars mod installed. Install `%s` with your mod manager.\n%s\n' "$file" "$notes" > notes.md
gh release create "$tag" "$file" --verify-tag --title "AvatarExtender $BUILD ($version) for Beat Saber 1.47.0" --notes-file notes.md ${more[@]+"${more[@]}"}
