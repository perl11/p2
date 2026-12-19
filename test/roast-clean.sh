# sourced by roast5.sh / roast6.sh: remove the files a test run leaves in the roast submodule.
# roast_snap DIR  remembers the untracked files of DIR; roast_clean DIR deletes the new ones
# (the tests write temporary files into their cwd; the submodule must stay clean in git status).
roast_snap() {
  roast_before=$(git -C "$1" ls-files --others 2>/dev/null)
}
roast_clean() {
  git -C "$1" ls-files --others 2>/dev/null | while IFS= read -r f; do
    printf '%s\n' "$roast_before" | grep -qxF -- "$f" || rm -rf -- "$1/$f"
  done
  # directories the tests made (git does not list empty ones)
  git -C "$1" clean -fdq 2>/dev/null || true
}
