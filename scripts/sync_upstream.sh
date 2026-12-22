#!/usr/bin/env bash
# Atualiza o RetroArch ou um core para um commit mais recente do upstream, mantendo as
# correcoes XP.
#
#   scripts/sync_upstream.sh                # RetroArch, ultimo commit
#   scripts/sync_upstream.sh v1.22.2        # RetroArch numa tag, branch ou SHA completo
#   scripts/sync_upstream.sh mgba [ref]     # um core: mgba, gpsp, genesis_plus_gx ou snes9x
#
# <pasta>.upstream (retroarch.upstream, cores/mgba.upstream, ...) guarda o commit upstream em
# que a pasta se baseia. O que mudou no upstream desde esse commit entra por cima das
# correcoes XP, num unico commit local. Se o upstream tiver mexido no mesmo codigo que uma
# correcao, o git para e lista os conflitos: resolve-os e faz "git cherry-pick --continue", ou
# desiste com "git cherry-pick --abort".
set -euo pipefail

NOME="retroarch"
case "${1:-}" in
  retroarch|mgba|gpsp|genesis_plus_gx|snes9x) NOME="$1"; shift ;;
esac
case "$NOME" in
  retroarch)       PASTA="retroarch";  REPO="libretro/RetroArch" ;;
  genesis_plus_gx) PASTA="cores/$NOME"; REPO="libretro/Genesis-Plus-GX" ;;
  *)               PASTA="cores/$NOME"; REPO="libretro/$NOME" ;;
esac
URL="https://github.com/$REPO.git"
cd "$(git rev-parse --show-toplevel)"

OLD="$(git show "HEAD:$PASTA.upstream")"
git fetch --quiet --depth 1 "$URL" "$OLD"
git fetch --quiet --depth 1 "$URL" "${1:-HEAD}"
NEW="$(git rev-parse 'FETCH_HEAD^{commit}')"

if [ "$OLD" = "$NEW" ]; then
  echo "$PASTA/ ja esta em $NEW"
  exit 0
fi

# Arvore com o commit upstream $1, sem alteracoes, em $PASTA e o respetivo marcador.
arvore() {
  local marcador arvore
  marcador="$(echo "$1" | git hash-object -w --stdin)"
  arvore="$(printf '040000 tree %s\t%s\n100644 blob %s\t%s.upstream\n' \
    "$(git rev-parse "$1^{tree}")" "$NOME" "$marcador" "$NOME" | git mktree)"
  if [ "$PASTA" != "$NOME" ]; then
    arvore="$(printf '040000 tree %s\t%s\n' "$arvore" "$(dirname "$PASTA")" | git mktree)"
  fi
  echo "$arvore"
}

BASE="$(git commit-tree "$(arvore "$OLD")" -m "$REPO upstream $OLD")"
DELTA="$(git commit-tree "$(arvore "$NEW")" -p "$BASE" \
  -m "Sync $REPO upstream ${OLD:0:10} -> ${NEW:0:10}" \
  -m "https://github.com/$REPO/compare/$OLD...$NEW")"
git cherry-pick "$DELTA"
