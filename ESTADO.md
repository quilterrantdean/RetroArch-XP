# Estado do projecto RetroArch-XP

Port do RetroArch (com quatro cores) para **Windows XP SP3, 32 bits**, numa
máquina com **Pentium 4 3.00 GHz (Prescott, SSE3)**. O upstream não compila
para XP, por isso tudo aqui é mantido como patches locais sobre o upstream,
importado para este repo (não se faz clone em tempo de build).

Este ficheiro é o registo vivo do que está feito, do que foi decidido e do
que falta. Se uma sessão nova começar do zero, lê isto primeiro.

## Bases upstream

| Pasta | Base | Onde |
|---|---|---|
| `retroarch/` | `611f24a9c8` | `retroarch.upstream` |
| `cores/mgba/` | `0756cfb071` | `cores/mgba.upstream` |
| `cores/gpsp/` | `6d362f608b` | `cores/gpsp.upstream` |
| `cores/genesis_plus_gx/` | `51348f6573` | `cores/genesis_plus_gx.upstream` |
| `cores/snes9x/` | `af870e0e46` | `cores/snes9x.upstream` |

Actualizações: `scripts/sync_upstream.sh [retroarch|mgba|gpsp|genesis_plus_gx|snes9x] [ref]`
faz cherry-pick do delta upstream por cima das correcções XP. Não apaga
ficheiros novos locais (ex.: `cores/snes9x/libretro/xp_compat.c`).

## Como se compila e testa

Workflows (GitHub Actions, MinGW i686 `gcc-mingw-w64-i686-win32`):

- `build-windows-xp.yml` — o `retroarch.exe`.
- `build-cores-xp.yml` — gpSP, Genesis Plus GX, Snes9x a partir de `cores/`.
- `build-mgba-xp.yml` — mGBA via CMake + `cmake/toolchain-xp-prescott.cmake`.
- `release-xp.yml` — corre os três e monta o pacote `RetroArch-XP`
  (artefacto), testado de seguida no Wine (`scripts/testar_pacote.py`):
  arranca, abre o menu com F1 real, carrega ROMs sintéticas nos cores e sai.
  Com uma tag `v*` publica também a Release.

Cada build de core audita os imports contra uma lista negra de símbolos/DLLs
que o XP não tem, e guarda a **lista completa de imports** no
`*-xp-audit.txt` do artefacto `core-<nome>-xp` (gerada por
`scripts/xp_imports.py`, um parser PE32 sem dependências).

**Importante:** o Wine carrega DLLs que o XP real recusa ("The specified
procedure could not be found"). CI verde + Wine verde **não** provam que uma
DLL corre no XP; só a tabela de imports prova. Foi exactamente assim que o
bug do Snes9x escapou (ver abaixo).

## Optimizações para o Prescott (medidas)

Blocos "XP" no fim de cada Makefile de core (`-march=prescott -mtune=prescott
-mfpmath=sse -DWINVER=0x0501 -D_WIN32_WINNT=0x0501`, subsistema 5.1):

- **Snes9x:** `-O2` sem LTO (o `-O3` era 1–3% mais lento nas caches pequenas
  do Prescott; LTO foi desligado a montante por miscompilações históricas).
- **gpSP:** `-O3` (o `-O2` era ~15% mais lento).
- **Genesis Plus GX:** `-O3 -flto=auto` (~6% sobre o `-O2` antigo).
- **mGBA:** `-O3` Release via CMake (toolchain Prescott, libgcc/libstdc++
  estáticas).

Nota: o Genesis sai com subsistema PE 4.0 em vez de 5.1 (o bloco XP não
sobrevive ao `SHARED` dele na ordem de linkagem). Carrega na mesma no XP —
cosmético, sem impacto conhecido.

## O que já foi corrigido (histórico por importância)

1. **Snes9x não carregava no XP real** — `ERROR_PROC_NOT_FOUND` com `.zip` e
   `.smc`, enquanto mGBA/gpSP/Genesis carregavam. Diagnóstico: despejo
   completo de imports via CI (parser `scripts/xp_imports.py`; a auditoria
   antiga só procurava uma lista negra curta). Causa: a libstdc++ estática
   do MinGW actual referencia, via dllimport (`__imp_…`), cinco APIs que só
   existem a partir do **Vista**: `InitializeConditionVariable`,
   `SleepConditionVariableCS`, `WakeConditionVariable`,
   `WakeAllConditionVariable`, `GetThreadId`. O core não usa threads C++;
   é código da libstdc++/winpthreads puxado na linkagem.
   Correcção (`cores/snes9x/libretro/xp_compat.c`, só `platform=win`):
   implementações locais dessas cinco funções com primitivas do XP
   (semáforo + secção crítica; `NtQueryInformationThread` para o id da
   thread), incluindo os ponteiros `__imp_` — definir só as funções não
   chega, o linker vai buscar os stubs ao `libkernel32.a`. Verificado:
   imports do kernel32 do snes9x passam de 64 para 63 símbolos, sem nenhum
   pós-XP. **Armadilha apanhada no teste no Wine:** as implementações
   apontadas pelos `__imp_` têm de ser `WINAPI` (stdcall) como os
   wrappers; com cdecl, cada chamada desalinhava a stack e a DLL crashava
   no primeiro uso da condição. Falta retestar na máquina XP real (ver TODO).
2. **Menu invisível com filtros de vídeo** (D3D8): abrir o menu reiniciava o
   device e deitava fora a frame em cache; com o core em pausa nenhuma frame
   nova chegava e o menu nunca era desenhado. Corrigido em `gfx/drivers/d3d8.c`.
3. **RetroAchievements podia pendurar para sempre** ("RA …" sem fim): todas
   as tentativas de login/rede têm agora um limite total de 60 s (antes só o
   login tinha limite, e a conexão/handshake podiam bloquear sem passo).
   Ver `2df2ec2` e `dec2424`.
4. **Fechar a janela / desligar o PC matava o processo** sem guardar nada:
   handler de consola do Windows + `WM_QUERYENDSESSION`/`WM_ENDSESSION`
   fazem o fecho normal (guardar config/chaves). QuickEdit desactivado
   também na consola do `cmd` pai (escritas de log podiam bloquear o exit).
5. **Conta RA perdia-se se o processo morresse**: o token/chave passa a ser
   guardado logo que muda, não só à saída limpa.
6. **GeForce FX 5200 (sem texturas NPOT)**: ícones NPOT e mipmaps corrigidos
   nos drivers D3D8/D3D9.
7. **Filtros de vídeo/aúdio**: os presets mais recentes (33 `.filt`, vários
   `.dsp`) compilados e verificados como embutidos.
8. **mGBA no XP**: as mesmas armadilhas do Vista (condition variables,
   `InitOnceExecuteOnce`, `SHGetKnownFolderPath`) resolvidas com shims em
   `cores/mgba/include/mgba-util/platform/windows/threading.h` e afins —
   foi o aviso que faltava para o caso do Snes9x.

## Por testar / TODO

- [ ] **Retestar o pacote novo na máquina XP real**, sobretudo o Snes9x com
      Zelda (`.zip` e `.smc`), e confirmar que abre e joga. É o único teste
      que prova o ponto 1 acima.
- [ ] Confirmar no XP real: login RetroAchievements (online), guardar/
      retomar, fechar pela janela do Windows (deve guardar e sair limpo),
      filtros de vídeo 2xBR/Scanline2x com o menu aberto.
- [ ] Publicar a primeira Release: `git tag v1.0 && git push origin v1.0`
      (o workflow `release-xp.yml` monta o zip e o teste no Wine faz parte).
- [ ] Avaliar a auditoria de imports: hoje é lista negra + despejo completo
      no artefacto. Se aparecer outro símbolo pós-XP novo, acrescentar à
      lista negra em `build-cores-xp.yml`/`build-mgba-xp.yml` (manter as
      duas listas iguais).
- [ ] (Cosmético) Subsistema 5.1 no Genesis Plus GX.
- [ ] Quando houver syncs upstream, vigiar: novos usos de APIs pós-XP nos
      cores (a auditoria deve apanhar), e o bloco XP no fim dos Makefiles
      continua a chegar às linhas de compilação (conferir com `make -n`).

## Notas de ambiente

- O sandbox pode ser reposto entre sessões (perde-se `/tmp` e o checkout
  volta à base). O estado que conta é o que está **pushado** nesta branch;
  recuperar com `git fetch` + fast-forward. Não guardar nada importante só
  no `/tmp`.
- Sem MinGW/Wine local: builds e testes correm na CI; resultados intermédios
  chegam via anotações dos jobs (mensagens curtas). Logs completos e
  artefactos nem sempre são descarregáveis do sandbox.
- Idioma do projecto: português (código, comentários, docs).
