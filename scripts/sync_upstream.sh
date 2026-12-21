#!/usr/bin/env bash
# Atualiza retroarch/ para um commit mais recente do upstream, mantendo as correcoes XP.
#
#   scripts/sync_upstream.sh            # master do libretro/RetroArch
#   scripts/sync_upstream.sh v1.22.2    # ou uma tag, branch ou SHA completo
#
# retroarch.upstream guarda o commit upstream em que retroarch/ se baseia. O que mudou no
# upstream desde esse commit entra por cima das correcoes XP, num unico commit local. Se o
# upstream tiver mexido no mesmo codigo que uma correcao, o git para e lista os conflitos:
# resolve-os e faz "git cherry-pick --continue", ou desiste com "git cherry-pick --abort".
set -euo pipefail

URL="https://github.com/libretro/RetroArch.git"
cd "$(git rev-parse --show-toplevel)"

OLD="$(git show HEAD:retroarch.upstream)"
git fetch --quiet --depth 1 "$URL" "$OLD"
git fetch --quiet --depth 1 "$URL" "${1:-master}"
NEW="$(git rev-parse 'FETCH_HEAD^{commit}')"

if [ "$OLD" = "$NEW" ]; then
  echo "retroarch/ ja esta em $NEW"
  exit 0
fi

# Arvore com o commit upstream $1, sem alteracoes, em retroarch/ e o respetivo marcador.
arvore() {
  local marcador
  marcador="$(echo "$1" | git hash-object -w --stdin)"
  printf '040000 tree %s\tretroarch\n100644 blob %s\tretroarch.upstream\n' \
    "$(git rev-parse "$1^{tree}")" "$marcador" | git mktree
}

BASE="$(git commit-tree "$(arvore "$OLD")" -m "RetroArch upstream $OLD")"
DELTA="$(git commit-tree "$(arvore "$NEW")" -p "$BASE" \
  -m "Sync RetroArch upstream ${OLD:0:10} -> ${NEW:0:10}" \
  -m "https://github.com/libretro/RetroArch/compare/$OLD...$NEW")"
git cherry-pick "$DELTA"
