#!/usr/bin/env bash
set -euo pipefail

FSWAP="${1:-./fswap}"
FSWAP="$(realpath "$FSWAP")"

TMPDIR="$(mktemp -d)"
export XDG_STATE_HOME="$TMPDIR/state"
trap 'rm -rf "$TMPDIR"' EXIT

PASS=0
FAIL=0

assert_eq() {
  local expected="$1" actual="$2" msg="$3"
  if [[ "$expected" == "$actual" ]]; then
    PASS=$((PASS + 1))
  else
    echo "FAIL: $msg (expected '$expected', got '$actual')"
    FAIL=$((FAIL + 1))
  fi
}

assert_fail() {
  local msg="$1"
  shift
  if "$@" >/dev/null 2>&1; then
    echo "FAIL: $msg (command succeeded unexpectedly)"
    FAIL=$((FAIL + 1))
  else
    PASS=$((PASS + 1))
  fi
}

inode_of() { stat -c '%i' "$1"; }
perms_of() { stat -c '%a' "$1"; }

echo "Running fswap test suite against $FSWAP..."

# 1. Version & Help
ver="$("$FSWAP" -V)"
assert_eq "fswap 1.1.0" "$ver" "-V prints version"
"$FSWAP" --help >/dev/null && PASS=$((PASS + 1))

# 2. Default file content swap (inodes & perms preserved)
printf 'alpha' > "$TMPDIR/f1"
printf 'beta' > "$TMPDIR/f2"
chmod 600 "$TMPDIR/f1"
chmod 644 "$TMPDIR/f2"
i1="$(inode_of "$TMPDIR/f1")"
i2="$(inode_of "$TMPDIR/f2")"

"$FSWAP" "$TMPDIR/f1" "$TMPDIR/f2"
assert_eq "beta" "$(cat "$TMPDIR/f1")" "content swap f1"
assert_eq "alpha" "$(cat "$TMPDIR/f2")" "content swap f2"
assert_eq "$i1" "$(inode_of "$TMPDIR/f1")" "content swap keeps f1 inode"
assert_eq "$i2" "$(inode_of "$TMPDIR/f2")" "content swap keeps f2 inode"
assert_eq "600" "$(perms_of "$TMPDIR/f1")" "content swap keeps f1 perms"
assert_eq "644" "$(perms_of "$TMPDIR/f2")" "content swap keeps f2 perms"

# 3. Undo content swap
"$FSWAP" -u
assert_eq "alpha" "$(cat "$TMPDIR/f1")" "undo content swap f1"
assert_eq "beta" "$(cat "$TMPDIR/f2")" "undo content swap f2"
assert_fail "second undo should fail" "$FSWAP" -u

# 4. Content + perms swap (-p) and undo
"$FSWAP" -p "$TMPDIR/f1" "$TMPDIR/f2"
assert_eq "beta" "$(cat "$TMPDIR/f1")" "-p swap f1 content"
assert_eq "alpha" "$(cat "$TMPDIR/f2")" "-p swap f2 content"
assert_eq "644" "$(perms_of "$TMPDIR/f1")" "-p swap f1 perms"
assert_eq "600" "$(perms_of "$TMPDIR/f2")" "-p swap f2 perms"
assert_eq "$i1" "$(inode_of "$TMPDIR/f1")" "-p swap keeps f1 inode"
assert_eq "$i2" "$(inode_of "$TMPDIR/f2")" "-p swap keeps f2 inode"

"$FSWAP" -u
assert_eq "600" "$(perms_of "$TMPDIR/f1")" "undo -p restores f1 perms"
assert_eq "644" "$(perms_of "$TMPDIR/f2")" "undo -p restores f2 perms"

# 5. Atomic file swap (-a) and undo
"$FSWAP" -a "$TMPDIR/f1" "$TMPDIR/f2"
assert_eq "beta" "$(cat "$TMPDIR/f1")" "-a swap f1 content"
assert_eq "alpha" "$(cat "$TMPDIR/f2")" "-a swap f2 content"
assert_eq "$i2" "$(inode_of "$TMPDIR/f1")" "-a swap exchanges f1 inode"
assert_eq "$i1" "$(inode_of "$TMPDIR/f2")" "-a swap exchanges f2 inode"
assert_eq "644" "$(perms_of "$TMPDIR/f1")" "-a swap moves f1 perms"
assert_eq "600" "$(perms_of "$TMPDIR/f2")" "-a swap moves f2 perms"

"$FSWAP" -u
assert_eq "$i1" "$(inode_of "$TMPDIR/f1")" "undo -a restores f1 inode"
assert_eq "$i2" "$(inode_of "$TMPDIR/f2")" "undo -a restores f2 inode"

# 6. Binary & empty file swap
dd if=/dev/urandom of="$TMPDIR/bin1" bs=65536 count=4 status=none
: > "$TMPDIR/bin2"
h1="$(sha256sum "$TMPDIR/bin1" | awk '{print $1}')"
h2="$(sha256sum "$TMPDIR/bin2" | awk '{print $1}')"
"$FSWAP" "$TMPDIR/bin1" "$TMPDIR/bin2"
assert_eq "$h2" "$(sha256sum "$TMPDIR/bin1" | awk '{print $1}')" "binary/empty swap bin1"
assert_eq "$h1" "$(sha256sum "$TMPDIR/bin2" | awk '{print $1}')" "binary/empty swap bin2"

# 7. Directory content swap (with trailing slashes, nested files, dotfiles, symlinks)
mkdir -p "$TMPDIR/d1/sub" "$TMPDIR/d2/other"
printf 'one' > "$TMPDIR/d1/sub/a.txt"
printf 'hidden' > "$TMPDIR/d1/.dot"
ln -s a.txt "$TMPDIR/d1/sub/link"
printf 'two' > "$TMPDIR/d2/other/b.txt"
chmod 750 "$TMPDIR/d1"
chmod 755 "$TMPDIR/d2"
di1="$(inode_of "$TMPDIR/d1")"
di2="$(inode_of "$TMPDIR/d2")"

"$FSWAP" "$TMPDIR/d1/" "$TMPDIR/d2/"
assert_eq "two" "$(cat "$TMPDIR/d1/other/b.txt")" "dir swap d1 has d2 content"
assert_eq "one" "$(cat "$TMPDIR/d2/sub/a.txt")" "dir swap d2 has d1 content"
assert_eq "hidden" "$(cat "$TMPDIR/d2/.dot")" "dir swap preserves dotfiles"
assert_eq "a.txt" "$(readlink "$TMPDIR/d2/sub/link")" "dir swap preserves inner symlinks"
assert_eq "$di1" "$(inode_of "$TMPDIR/d1")" "dir content swap keeps d1 inode"
assert_eq "$di2" "$(inode_of "$TMPDIR/d2")" "dir content swap keeps d2 inode"
assert_eq "750" "$(perms_of "$TMPDIR/d1")" "dir content swap keeps d1 perms"
assert_eq "755" "$(perms_of "$TMPDIR/d2")" "dir content swap keeps d2 perms"

# 8. Atomic directory swap
"$FSWAP" -a "$TMPDIR/d1" "$TMPDIR/d2"
assert_eq "$di2" "$(inode_of "$TMPDIR/d1")" "atomic dir swap exchanges d1 inode"
assert_eq "$di1" "$(inode_of "$TMPDIR/d2")" "atomic dir swap exchanges d2 inode"
assert_eq "one" "$(cat "$TMPDIR/d1/sub/a.txt")" "atomic dir swap restores d1 content"

# 9. Atomic symlink swap (including broken symlinks)
ln -s /nonexistent_target_1 "$TMPDIR/sym1"
ln -s /nonexistent_target_2 "$TMPDIR/sym2"
"$FSWAP" -a "$TMPDIR/sym1" "$TMPDIR/sym2"
assert_eq "/nonexistent_target_2" "$(readlink "$TMPDIR/sym1")" "atomic broken symlink swap sym1"
assert_eq "/nonexistent_target_1" "$(readlink "$TMPDIR/sym2")" "atomic broken symlink swap sym2"

# 10. Dry-run (-n)
printf 'stay1' > "$TMPDIR/dry1"
printf 'stay2' > "$TMPDIR/dry2"
"$FSWAP" -n "$TMPDIR/dry1" "$TMPDIR/dry2" >/dev/null
assert_eq "stay1" "$(cat "$TMPDIR/dry1")" "dry-run does not modify dry1"
assert_eq "stay2" "$(cat "$TMPDIR/dry2")" "dry-run does not modify dry2"

# 11. Dash-prefixed filenames with --
printf 'dash1' > "$TMPDIR/-a"
printf 'dash2' > "$TMPDIR/-b"
(cd "$TMPDIR" && "$FSWAP" -- -a -b)
assert_eq "dash2" "$(cat "$TMPDIR/-a")" "-- handles dash-prefixed filename -a"
assert_eq "dash1" "$(cat "$TMPDIR/-b")" "-- handles dash-prefixed filename -b"

# 12. Error handling & safety checks
assert_fail "missing args" "$FSWAP"
assert_fail "one arg" "$FSWAP" "$TMPDIR/f1"
assert_fail "three args" "$FSWAP" "$TMPDIR/f1" "$TMPDIR/f2" "$TMPDIR/dry1"
assert_fail "unknown flag" "$FSWAP" -z "$TMPDIR/f1" "$TMPDIR/f2"
assert_fail "--undo with args" "$FSWAP" -u "$TMPDIR/f1" "$TMPDIR/f2"
assert_fail "non-existent file" "$FSWAP" "$TMPDIR/nope" "$TMPDIR/f1"
assert_fail "file vs dir" "$FSWAP" "$TMPDIR/f1" "$TMPDIR/d1"
assert_fail "same file" "$FSWAP" "$TMPDIR/f1" "$TMPDIR/f1"
assert_fail "dir inside dir" "$FSWAP" "$TMPDIR/d1" "$TMPDIR/d1/sub"

# Read-only file must fail cleanly without corrupting content
printf 'precious' > "$TMPDIR/ro"
printf 'other' > "$TMPDIR/rw"
chmod 444 "$TMPDIR/ro"
assert_fail "read-only file fails pre-flight" "$FSWAP" "$TMPDIR/ro" "$TMPDIR/rw"
assert_eq "precious" "$(cat "$TMPDIR/ro")" "read-only file content preserved"
assert_eq "other" "$(cat "$TMPDIR/rw")" "other file content preserved on failure"
chmod 644 "$TMPDIR/ro"

echo "Results: $PASS passed, $FAIL failed."
[[ "$FAIL" -eq 0 ]]
