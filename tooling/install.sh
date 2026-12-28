#!/bin/sh
# POSIX installer for relocatable Erydan release archives.
# Supports user-local install, custom prefixes, SHA-256 verification, atomic
# replacement with rollback, and safe uninstall. Never modifies shell profiles,
# runs telemetry, or overwrites unrelated files.
set -eu

PREFIX="${HOME}/.local"
MODE="install"
SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

usage() {
  cat <<'EOF'
Usage: install.sh [--prefix DIR] [--verify-only] [--uninstall] [--help]

  --prefix DIR    Install or uninstall under DIR (default: $HOME/.local)
  --verify-only   Verify SHA256SUMS without installing any files
  --uninstall     Safely remove files recorded by a previous Erydan install
  --help          Show this message
EOF
}

while [ "$#" -gt 0 ]; do
  case "$1" in
    --prefix)
      if [ "$#" -lt 2 ] || [ -z "$2" ]; then
        printf '%s\n' "error: --prefix requires a non-empty directory" >&2
        exit 2
      fi
      PREFIX="$2"
      shift 2
      ;;
    --prefix=*)
      PREFIX="${1#--prefix=}"
      if [ -z "$PREFIX" ]; then
        printf '%s\n' "error: --prefix requires a non-empty directory" >&2
        exit 2
      fi
      shift
      ;;
    --verify-only)
      MODE="verify"
      shift
      ;;
    --uninstall)
      MODE="uninstall"
      shift
      ;;
    --help|-h)
      usage
      exit 0
      ;;
    *)
      printf 'error: unknown option: %s\n' "$1" >&2
      usage >&2
      exit 2
      ;;
  esac
done

sha256_of() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" | awk '{print $1}'
  elif command -v shasum >/dev/null 2>&1; then
    shasum -a 256 "$1" | awk '{print $1}'
  else
    printf '%s\n' "error: neither sha256sum nor shasum found" >&2
    exit 1
  fi
}

verify_sums() {
  sums_file="$SCRIPT_DIR/SHA256SUMS"
  if [ ! -f "$sums_file" ]; then
    printf '%s\n' "error: SHA256SUMS not found in archive" >&2
    exit 1
  fi
  count=0
  while IFS= read -r line || [ -n "$line" ]; do
    [ -z "$line" ] && continue
    expected="${line%%  *}"
    rel="${line#*  }"
    if [ -z "$expected" ] || [ -z "$rel" ] || [ "$rel" = "$line" ]; then
      printf '%s\n' "error: malformed SHA256SUMS entry" >&2
      exit 1
    fi
    case "$rel" in
      /*|../*|*/../*|*/..)
        printf 'error: unsafe path in SHA256SUMS: %s\n' "$rel" >&2
        exit 1
        ;;
    esac
    target="$SCRIPT_DIR/$rel"
    if [ ! -f "$target" ] || [ -L "$target" ]; then
      printf 'error: missing or symlinked archive file: %s\n' "$rel" >&2
      exit 1
    fi
    actual="$(sha256_of "$target")"
    if [ "$actual" != "$expected" ]; then
      printf 'error: checksum mismatch for %s\n' "$rel" >&2
      exit 1
    fi
    count=$((count + 1))
  done < "$sums_file"
  if [ "$count" -eq 0 ]; then
    printf '%s\n' "error: SHA256SUMS is empty" >&2
    exit 1
  fi
  printf 'verified %d archive files\n' "$count"
}

MANIFEST_REL="share/erydan/.installed-manifest"
MARKER="erydan-install-v1"

in_manifest() {
  needle="$1"
  mf="$2"
  [ -f "$mf" ] || return 1
  while IFS= read -r mline || [ -n "$mline" ]; do
    if [ "$mline" = "$needle" ]; then
      return 0
    fi
  done < "$mf"
  return 1
}

remove_empty_dirs() {
  for d in \
    "$PREFIX/share/erydan/editors/vscode/snippets" \
    "$PREFIX/share/erydan/editors/vscode/syntaxes" \
    "$PREFIX/share/erydan/editors/vscode" \
    "$PREFIX/share/erydan/editors" \
    "$PREFIX/share/erydan/examples/edition" \
    "$PREFIX/share/erydan/examples/backend" \
    "$PREFIX/share/erydan/examples/library" \
    "$PREFIX/share/erydan/examples/portable" \
    "$PREFIX/share/erydan/examples/system" \
    "$PREFIX/share/erydan/examples" \
    "$PREFIX/share/erydan/docs/language" \
    "$PREFIX/share/erydan/docs/internals" \
    "$PREFIX/share/erydan/docs" \
    "$PREFIX/share/erydan" \
    "$PREFIX/lib/erydan" \
    "$PREFIX/bin"; do
    if [ -d "$d" ]; then
      rmdir "$d" 2>/dev/null || true
    fi
  done
}

if [ "$MODE" = "verify" ]; then
  verify_sums
  exit 0
fi

if [ "$MODE" = "uninstall" ]; then
  mf="$PREFIX/$MANIFEST_REL"
  if [ ! -f "$mf" ] || [ -L "$mf" ]; then
    printf '%s\n' "error: no Erydan installation manifest found at prefix" >&2
    exit 1
  fi
  first=""
  IFS= read -r first < "$mf" || true
  if [ "$first" != "$MARKER" ]; then
    printf '%s\n' "error: manifest marker mismatch; refusing to uninstall" >&2
    exit 1
  fi
  while IFS= read -r rel || [ -n "$rel" ]; do
    [ "$rel" = "$MARKER" ] && continue
    [ -z "$rel" ] && continue
    case "$rel" in
      /*|../*|*/../*|*/..)
        printf 'error: unsafe path in manifest: %s\n' "$rel" >&2
        exit 1
        ;;
    esac
    rm -f -- "$PREFIX/$rel"
  done < "$mf"
  rm -f -- "$mf"
  remove_empty_dirs
  printf 'uninstalled Erydan from %s\n' "$PREFIX"
  exit 0
fi

# Install mode
verify_sums
mkdir -p -- "$PREFIX"
PREFIX="$(CDPATH= cd -- "$PREFIX" && pwd)"

OLD_MANIFEST="$PREFIX/$MANIFEST_REL"
if [ -e "$OLD_MANIFEST" ] && [ ! -f "$OLD_MANIFEST" ]; then
  printf '%s\n' "error: existing manifest path is not a regular file" >&2
  exit 1
fi
if [ -f "$OLD_MANIFEST" ]; then
  first=""
  IFS= read -r first < "$OLD_MANIFEST" || true
  if [ "$first" != "$MARKER" ]; then
    printf '%s\n' "error: existing manifest is not owned by Erydan" >&2
    exit 1
  fi
fi

# Check that we will never overwrite an unrelated file.
NEW_LIST="$SCRIPT_DIR/SHA256SUMS"
while IFS= read -r line || [ -n "$line" ]; do
  [ -z "$line" ] && continue
  rel="${line#*  }"
  case "$rel" in
    bin/erydan|lib/erydan/*|share/erydan/*)
      dst="$PREFIX/$rel"
      if [ -e "$dst" ] || [ -L "$dst" ]; then
        if ! in_manifest "$rel" "$OLD_MANIFEST"; then
          printf 'error: refusing to overwrite unrelated file: %s\n' "$dst" >&2
          exit 1
        fi
      fi
      ;;
  esac
done < "$NEW_LIST"

if [ -e "$PREFIX/bin/ery" ] || [ -L "$PREFIX/bin/ery" ]; then
  if ! in_manifest "bin/ery" "$OLD_MANIFEST"; then
    printf 'error: refusing to overwrite unrelated file: %s\n' "$PREFIX/bin/ery" >&2
    exit 1
  fi
fi

STAGE="$(mktemp -d "$PREFIX/.erydan-stage-XXXXXX")"
BACKUP="$(mktemp -d "$PREFIX/.erydan-backup-XXXXXX")"
MOVED=""

rollback() {
  rc="$?"
  if [ "$rc" -ne 0 ] && [ -n "$MOVED" ]; then
    printf '%s\n' "install failed; rolling back previous files" >&2
    printf '%s' "$MOVED" | while IFS= read -r rel || [ -n "$rel" ]; do
      [ -z "$rel" ] && continue
      rm -f -- "$PREFIX/$rel"
      if [ -e "$BACKUP/$rel" ] || [ -L "$BACKUP/$rel" ]; then
        mkdir -p -- "$(dirname -- "$PREFIX/$rel")"
        mv -f -- "$BACKUP/$rel" "$PREFIX/$rel"
      fi
    done
  fi
  rm -rf -- "$STAGE" "$BACKUP"
}
trap rollback EXIT INT TERM

# Build staged files and new manifest before touching $PREFIX destinations.
STAGED_MANIFEST="$STAGE/manifest"
printf '%s\n' "$MARKER" > "$STAGED_MANIFEST"
while IFS= read -r line || [ -n "$line" ]; do
  [ -z "$line" ] && continue
  rel="${line#*  }"
  case "$rel" in
    bin/erydan|lib/erydan/*|share/erydan/*)
      mkdir -p -- "$(dirname -- "$STAGE/$rel")"
      cp -p -- "$SCRIPT_DIR/$rel" "$STAGE/$rel"
      printf '%s\n' "$rel" >> "$STAGED_MANIFEST"
      ;;
  esac
done < "$NEW_LIST"
mkdir -p -- "$STAGE/bin"
ln -s -- "erydan" "$STAGE/bin/ery"
printf '%s\n' "bin/ery" >> "$STAGED_MANIFEST"

# Atomically swap each file into place, recording every moved path for rollback.
while IFS= read -r rel || [ -n "$rel" ]; do
  [ "$rel" = "$MARKER" ] && continue
  [ -z "$rel" ] && continue
  dst="$PREFIX/$rel"
  if [ -e "$dst" ] || [ -L "$dst" ]; then
    mkdir -p -- "$(dirname -- "$BACKUP/$rel")"
    mv -f -- "$dst" "$BACKUP/$rel"
  fi
  mkdir -p -- "$(dirname -- "$dst")"
  MOVED="$MOVED$rel
"
  mv -f -- "$STAGE/$rel" "$dst"
done < "$STAGED_MANIFEST"

mkdir -p -- "$(dirname -- "$OLD_MANIFEST")"
mv -f -- "$STAGED_MANIFEST" "$OLD_MANIFEST"

# Clean up files from an older Erydan install that are no longer in the release.
if [ -f "$BACKUP/$MANIFEST_REL" ]; then
  while IFS= read -r old_rel || [ -n "$old_rel" ]; do
    [ "$old_rel" = "$MARKER" ] && continue
    [ -z "$old_rel" ] && continue
    if ! in_manifest "$old_rel" "$OLD_MANIFEST"; then
      rm -f -- "$PREFIX/$old_rel"
    fi
  done < "$BACKUP/$MANIFEST_REL"
fi

rm -rf -- "$STAGE" "$BACKUP"
MOVED=""
printf 'installed Erydan to %s\n' "$PREFIX"
case ":$PATH:" in
  *":$PREFIX/bin:"*) ;;
  *)
    printf 'note: add %s/bin to your PATH to run ery directly\n' "$PREFIX"
    ;;
esac
