# fswap

`fswap` is a fast, lightweight command-line utility written in C++17 for Linux that swaps the contents, directory trees, or filesystem entries of two files or directories.

Unlike traditional `mv` hacks, `fswap` defaults to swapping **only contents**, preserving original file inodes, paths, ownership, and `chmod` permissions. For directories, it swaps everything inside them while keeping the top-level directories and their attributes in place. It also supports atomic filesystem-level swaps via the Linux kernel's `renameat2(RENAME_EXCHANGE)` system call.

<div align="center">
  <img src="assets/fswap-demo.gif" alt="fswap demo in terminal" width="800">
</div>

## Features

- **Files & Directories:** Works seamlessly with both regular files and entire directory trees.
- **Safe by Default:** Swaps contents while keeping original paths, inodes, and permissions intact. Performs pre-flight permission checks and automatic rollback on failure.
- **Fast Directory Swaps:** Uses `rename()` on top-level entries when both directories are on the same filesystem (falling back to recursive copy across devices).
- **Atomic Swapping (`-a`):** Instant exchange using kernel `renameat2(RENAME_EXCHANGE)` for files, directories, and symlinks (with automatic fallback to content + permission swap if cross-device or unsupported).
- **Permission Exchange (`-p`):** Swap `chmod` permissions along with content in default mode.
- **Dry Run (`-n`):** Preview what a swap or undo operation would do without modifying anything.
- **Undo Support (`-u`):** Single-level undo (stored in `$XDG_STATE_HOME/fswap/last_swap`, defaulting to `~/.local/state/fswap/last_swap`) to safely revert your last swap.
- **Combined Flags & Shell Completions:** Supports short flag chaining (e.g., `fswap -av`, `fswap -np`), `--` separator for dash-prefixed filenames, and ships with Bash and Zsh completions.

## Installation

### Download Binary (Easiest)

Download the pre-compiled binary from the [Releases](https://github.com/ReBuss666/fswap/releases) page, make it executable, and move it into your `PATH`:

```bash
chmod +x fswap
sudo mv fswap /usr/local/bin/
```

### From Source

```bash
git clone https://github.com/ReBuss666/fswap.git
cd fswap
make
sudo make install
```

Or run the included `./setup.sh` script. To run the test suite:

```bash
make test
```

### Arch Linux (Local PKGBUILD)

```bash
git clone https://github.com/ReBuss666/fswap.git
cd fswap
makepkg -si
```

## Usage

```bash
fswap [FLAGS] <path1> <path2>
fswap -u [-v] [-n]
```

### Flags

| Short | Long Flag   | Description                                                                                                                                                     |
| ----- | ----------- | --------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| `-a`  | `--atomic`  | Use kernel `RENAME_EXCHANGE` (swaps entries entirely, including inodes, ownership, and permissions). Falls back to content + permission swap on cross-device links. |
| `-p`  | `--perms`   | Swap `chmod` permissions along with contents (used in default content mode).                                                                                    |
| `-u`  | `--undo`    | Revert the last swap operation using the saved state.                                                                                                           |
| `-n`  | `--dry-run` | Show what would be done without modifying files or state.                                                                                                       |
| `-v`  | `--verbose` | Print detailed execution logs.                                                                                                                                  |
| `-V`  | `--version` | Display version information.                                                                                                                                    |
| `-h`  | `--help`    | Display help menu.                                                                                                                                              |

### Examples

```bash
# Default content swap (permissions and inodes stay on their original paths)
fswap config.json config.json.bak

# Swap two directories (contents inside are swapped)
fswap dir_v1 dir_v2

# Instant atomic swap for large files, directories, or symlinks (same filesystem)
fswap -a large_v1.iso large_v2.iso

# Swap content AND permissions for scripts
fswap -p script1.sh script2.sh

# Preview a swap without making changes
fswap -n -a /var/www/site_v1 /var/www/site_v2

# Verbose atomic swap with detailed output
fswap -av /var/www/site_v1 /var/www/site_v2

# Swap files whose names start with a dash
fswap -- -file1 -file2

# Undo the last operation
fswap -u
```

## How It Works

1. **Default Mode (Content Swap):**
   - **Files:** Safely copies data through a private `0600` temporary file (`mkstemp`), with pre-flight access checks and rollback if writing fails.
   - **Directories:** On the same filesystem, moves top-level entries through a private `0700` temporary directory (`mkdtemp`) via `rename()`. Across filesystems, falls back to recursive copy preserving symlinks.
2. **Atomic Mode (`-a`):** Calls `syscall(SYS_renameat2, ..., RENAME_EXCHANGE)` to exchange both paths atomically at the filesystem level.
3. **Undo State:** Every successful swap saves its mode and normalized absolute paths (with `0600` permissions) to `$XDG_STATE_HOME/fswap/last_swap` (or `~/.local/state/fswap/last_swap`), enabling instant rollback via `fswap -u`.

## License

MIT
