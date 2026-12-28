#!/bin/sh
# POSIX installer for relocatable Erydan release archives.
# Supports user-local install, custom prefixes, SHA-256 verification, atomic
# replacement with rollback, and safe uninstall. Never modifies shell profiles,
# runs telemetry, or overwrites unrelated files.
set -eu

PREFIX="${HOME:+$HOME/.local}"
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

if [ -z "$PREFIX" ] && [ "$MODE" != "verify" ]; then
  printf '%s\n' "error: HOME is not set; pass --prefix" >&2
  exit 2
fi

# Compares every file with its line, by one process for all of them.
sums_hold() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum -c SHA256SUMS
  elif command -v shasum >/dev/null 2>&1; then
    shasum -a 256 -c SHA256SUMS
  else
    printf '%s\n' "neither sha256sum nor shasum found"
    return 1
  fi 2>/dev/null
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
    if [ -z "$expected" ] || [ -z "$rel" ] || [ "$rel" = "$line" ] ||
      [ "${#expected}" -ne 64 ]; then
      printf '%s\n' "error: malformed SHA256SUMS entry" >&2
      exit 1
    fi
    case "$expected" in
      *[!0-9a-f]*) # the tools below would skip such a line
        printf '%s\n' "error: malformed SHA256SUMS entry" >&2
        exit 1
        ;;
    esac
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
    count=$((count + 1))
  done < "$sums_file"
  if [ "$count" -eq 0 ]; then
    printf '%s\n' "error: SHA256SUMS is empty" >&2
    exit 1
  fi
  if ! found="$(cd -- "$SCRIPT_DIR" && sums_hold)"; then
    printf '%s\n' "$found" | while IFS= read -r line; do
      case "$line" in
        *": OK") ;;
        *) printf 'error: checksum mismatch: %s\n' "$line" >&2 ;;
      esac
    done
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

# The old manifest says what is removed below, so its paths are checked first.
if [ -f "$OLD_MANIFEST" ]; then
  while IFS= read -r rel || [ -n "$rel" ]; do
    case "$rel" in
      /*|../*|*/../*|*/..)
        printf 'error: unsafe path in manifest: %s\n' "$rel" >&2
        exit 1
        ;;
    esac
  done < "$OLD_MANIFEST"
fi

STAGE=""
BACKUP=""
TOUCHED=""

# Runs at every exit. Until the last step TOUCHED names each path that may have
# changed, and BACKUP has a copy of each that was there before.
finish() {
  rc="$?"
  trap '' HUP INT TERM
  if [ -n "$TOUCHED" ]; then
    [ "$rc" -ne 0 ] || rc=1
    printf '%s\n' "install failed; rolling back previous files" >&2
    printf '%s' "$TOUCHED" | while IFS= read -r rel; do
      if [ -e "$BACKUP/files/$rel" ] || [ -L "$BACKUP/files/$rel" ]; then
        mkdir -p -- "$(dirname -- "$PREFIX/$rel")"
        mv -f -- "$BACKUP/files/$rel" "$PREFIX/$rel"
      elif ! in_manifest "$rel" "$BACKUP/manifest"; then
        rm -f -- "$PREFIX/$rel"
      fi
    done
    if [ -f "$BACKUP/manifest" ]; then
      mv -f -- "$BACKUP/manifest" "$OLD_MANIFEST"
    else
      rm -f -- "$OLD_MANIFEST"
    fi
  fi
  [ -z "$STAGE" ] || rm -rf -- "$STAGE"
  [ -z "$BACKUP" ] || rm -rf -- "$BACKUP"
  exit "$rc"
}
trap finish EXIT
trap 'exit 129' HUP
trap 'exit 130' INT
trap 'exit 143' TERM
STAGE="$(mktemp -d "$PREFIX/.erydan-stage-XXXXXX")"
BACKUP="$(mktemp -d "$PREFIX/.erydan-backup-XXXXXX")"

# Makes the directory of a file.
ready() {
  [ -d "${1%/*}" ] || mkdir -p -- "${1%/*}"
}

# Build staged files and new manifest before touching $PREFIX destinations.
NEW_MANIFEST="$STAGE/manifest"
printf '%s\n' "$MARKER" > "$NEW_MANIFEST"
while IFS= read -r line || [ -n "$line" ]; do
  [ -z "$line" ] && continue
  rel="${line#*  }"
  case "$rel" in
    bin/erydan|lib/erydan/*|share/erydan/*)
      ready "$STAGE/files/$rel"
      cp -p -- "$SCRIPT_DIR/$rel" "$STAGE/files/$rel"
      printf '%s\n' "$rel" >> "$NEW_MANIFEST"
      ;;
  esac
done < "$NEW_LIST"
mkdir -p -- "$STAGE/files/bin"
ln -s -- "erydan" "$STAGE/files/bin/ery"
printf '%s\n' "bin/ery" >> "$NEW_MANIFEST"

# While files change, the manifest names those of both releases. An install that
# is killed can then be repeated, and nothing is left without an owner.
BOTH="$STAGE/both"
cat "$NEW_MANIFEST" > "$BOTH"
if [ -f "$OLD_MANIFEST" ]; then
  cp -p -- "$OLD_MANIFEST" "$BACKUP/manifest"
  while IFS= read -r rel || [ -n "$rel" ]; do
    [ -z "$rel" ] && continue
    in_manifest "$rel" "$NEW_MANIFEST" || printf '%s\n' "$rel" >> "$BOTH"
  done < "$BACKUP/manifest"
fi
sync # a rename may reach the disk before the bytes of its file

# Notes a path before it changes and keeps what is there.
keep() {
  TOUCHED="$TOUCHED$1
"
  if [ -e "$PREFIX/$1" ] || [ -L "$PREFIX/$1" ]; then
    ready "$BACKUP/files/$1"
    cp -pP -- "$PREFIX/$1" "$BACKUP/part"
    mv -f -- "$BACKUP/part" "$BACKUP/files/$1"
  fi
}
# Each file is replaced by a rename, so its path is never without one.
place() {
  keep "$1"
  ready "$PREFIX/$1"
  mv -f -- "$STAGE/files/$1" "$PREFIX/$1"
}

mkdir -p -- "$(dirname -- "$OLD_MANIFEST")"
TOUCHED="$MANIFEST_REL
"
mv -f -- "$BOTH" "$OLD_MANIFEST"
while IFS= read -r rel || [ -n "$rel" ]; do
  case "$rel" in
    "$MARKER"|""|bin/erydan) ;;
    *) place "$rel" ;;
  esac
done < "$NEW_MANIFEST"
# The compiler is last: until then the old one runs and says its version.
place bin/erydan
# Files of the older release that this one does not have.
if [ -f "$BACKUP/manifest" ]; then
  while IFS= read -r rel || [ -n "$rel" ]; do
    [ -z "$rel" ] && continue
    if ! in_manifest "$rel" "$NEW_MANIFEST"; then
      keep "$rel"
      rm -f -- "$PREFIX/$rel"
    fi
  done < "$BACKUP/manifest"
fi
mv -f -- "$NEW_MANIFEST" "$OLD_MANIFEST"
TOUCHED=""

printf 'installed Erydan to %s\n' "$PREFIX"
case ":$PATH:" in
  *":$PREFIX/bin:"*) ;;
  *)
    printf 'note: add %s/bin to your PATH to run ery directly\n' "$PREFIX"
    ;;
esac
