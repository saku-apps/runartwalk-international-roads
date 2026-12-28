set -euo pipefail
cd tiles/out
mapfile -t files < <(printf '%s\n' *.roads | sort)
[[ ${#files[@]} -ge 10 && ${#files[@]} -le 990 ]]
for f in "${files[@]}";do
  [[ "$f" =~ ^[a-z]+_[0-9]+_[0-9]+_[0-3]*-[0-9-]+\.roads$ && -f "$f" && ! -L "$f" ]]
done
gh release create "$TAG" -R "$GITHUB_REPOSITORY" --draft --target "$GITHUB_SHA" --notes "© OpenStreetMap contributors, ODbL 1.0. Geofabrik and OpenStreetMap France extracts. See README."
for ((i=0;i<${#files[@]};i+=6));do
  gh release upload "$TAG" -R "$GITHUB_REPOSITORY" "${files[@]:i:6}" || { sleep 70; gh release upload "$TAG" -R "$GITHUB_REPOSITORY" --clobber "${files[@]:i:6}"; }
  echo "sent $i of ${#files[@]}"
  sleep 6
done
gh release edit "$TAG" -R "$GITHUB_REPOSITORY" --draft=false --latest=false
