#!/usr/bin/env bash
set -euo pipefail

echo "=> Building fswap..."
make

echo "=> Installing fswap (requires root privileges)..."
sudo make install

echo "=> Done! Run 'fswap -h' for usage information."
echo "=> You may need to restart your shell for tab completions to take effect."
