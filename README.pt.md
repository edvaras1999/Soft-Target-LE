# SoftTarget LE (português)

Plugin SKSE sem scripts Papyrus no jogo para Skyrim LE 1.9.32 + SKSE 1.7.3, com menu MCM do SkyUI. Versão atual: **0.33.2** (fase 1). Versão em espanhol: [README.md](README.md).

## Resumo
Lock-On próprio (F / M3 / R3), SoftTarget (perfil FreeCam/Coeus), previsão de disparo, perfis Normal e FreeCam, sensores do ambiente estilo RaySense (para animações OAR), ajuda em vigas e bordas, DMK/Keytrace, interruptor geral e Reparar, pausa nos menus, escolha do dispositivo de entrada. Detalhes e instalação: ver o README em espanhol.

## Atualizar de uma versão anterior
Substituir `SoftTargetLE.ini` por inteiro e apagar `Textures\Effects\Gradients\SoftTarget_*.dds` (eram do Instinto).

## Compilar
Aba **Actions** > "Build SoftTarget LE" > Run workflow. Descarregar o artefacto **SoftTargetLE-instalacao** e instalar com o MO2.

## v0.33.2

- **Dois pacotes** a partir do mesmo código (o workflow gera ambos): `SoftTargetLE-KHAOS-instalacao` (menu KHA-OS, sem Papyrus, sem MCM e sem `SoftTarget.esp`) e `SoftTargetLE-MCM-instalacao` (menu MCM, scripts e `SoftTarget.esp`, sem exports `KHAOS_*`). Usar só um. A primeira linha do log diz o pacote.
- **Item único de perfil** no menu KHA-OS: Automático / Normal / FreeCam. Grava `ProfileAuto` e `ProfileMode` de forma coerente (antes, com o automático ligado, escolher Normal não tinha efeito e o menu não avisava). O MCM fica como estava.
- O log diz **que chaves do ini mudam** em cada releitura (`config changed: chave antes -> depois`) e porque foi escolhido o perfil ativo.

## v0.33.1

- Só diagnóstico: com `Verbose=1` e o arco puxado com lock, o log traz linhas `bowpitch:` (inclinação pedida e real, distância e altura da câmara) para corrigir a inclinação vertical com o arco.

## v0.33.0

- **Prioridade de alvo no F** (`LockPriority`, menu KHA-OS > Lock / Mira): 0 = o mais perto da mira (como antes), 1 = o mais perto de ti, 2 = quem te atacou há pouco, 3 = **automático por combate**.
- **Modo automático por combate:** o lock passa sozinho para quem acertas ou quem te acerta (evento de golpe do jogo, sem Papyrus). Pausa mínima entre trocas (`LockAutoSwitchGapMs`, 1500 ms), respeita uma troca manual recente, ignora aliados, mortos e seguidores. `LockAutoStart=1` faz também travar sozinho ao entrar em combate; depois de largares o lock com a tecla não volta a travar durante `LockAutoReleaseMs` (3000 ms).
- **Último alvo:** se a mira não tem ninguém, F volta ao último alvo perdido há menos de `LockLastTargetMs` (3000 ms), se estiver vivo, visível e ao alcance.
- **Paragem suave da câmara** (`LockSoftReleaseMs`, 250 ms, só perfil Normal): quando o alvo morre, fica atrás de uma parede ou longe demais, a câmara abranda em vez de parar de repente. O FreeCam não é tocado.
- **Aviso de alcance:** o ponto (aspetos 0 e 1) pisca quando te aproximas do limite de distância ou perdes a visão (`LockRangeWarn`, `LockRangeWarnPercent`).
- Logs novos do Edge (guarda ativa de novo) e do Wall Lean (espera, publicado, bloqueado, portas).
- Nota de compilação: o `GameEvents.cpp` do SKSE entra no projeto (evento de golpe).

## v0.32.2
- **Trilho da viga**: a zona sem correção da 0.32.0/0.32.1 era maior que as vigas finas e o jogador só era puxado quando já estava a sair. Agora é proporcional à largura (25% da meia-largura, mínimo 1,5), com histerese e taxa de rotação limitada a 0,8 rad/s. Valores por defeito repostos: `BeamRailMaxDegrees=14`, `BeamRailSmoothMs=250`. O log traz uma linha por segundo no trilho (`beam rail: offset ..., half-width ..., dead zone ..., tilt ..., speed factor ...`).
- **Ponto no ecrã**: some logo quando o alvo morre ou se perde (só a tecla do lock mantém a animação de saída, agora de 300 ms); não se mostra num alvo a morrer; a atualização do ponto não fica presa a uma tarefa pendente mais de 200 ms.
- Corrigido na 0.32.1: o receptor de input não era registado porque `DiagInputSink` se lia antes do `.ini`.

## v0.32.0
- **Menu KHA-OS**: o DLL exporta a API v2 do KHA-OS (`KHAOS_Query`, `KHAOS_SetHosted`, `KHAOS_ToggleMenu`, `KHAOS_IsMenuOpen`, `KHAOS_RenderFrame`, `KHAOS_ProcessWndProc`). Categoria "Gameplay" (nome provisório). Seis abas (Geral, Lock/Mira, Arco, RaySense, Ponto, Diagnóstico) em inglês, português e espanhol (`Language` 0/1/2). Grava no `SoftTargetLE.ini`, que o mod relê sozinho. Com o menu aberto o mod não lê nem escreve no jogo. O MCM do SkyUI não mudou.
- **Correr (Shift + andar)** iniciado em estado normal, fora de qualquer animação RaySense, ignora Beam e Edge até largar. Se já estavas numa animação (viga, borda, salto), ela continua. Saltar também solta.
- **Edge**: o EdgeGuard larga ao fim de `EdgeReleaseMs` (400) a empurrar contra a queda e fica largo enquanto continuas a empurrar (volta 0,5 s depois). Cair andando já não obriga a saltar.
- **Beam**: menos zigzag no trilho (zona morta com piso de 5 unidades e histerese, inclinação máxima `BeamRailMaxDegrees`=10, suavização `BeamRailSmoothMs`=350, rumo limitado a 0,5 rad/s, linha da viga filtrada a 20%).
- **Wall Lean**: só é publicado depois de `WallLeanDelayMs` (2500 ms) parado junto à parede; portas não contam; com diálogo ou controlo da IA o tempo reinicia. Ao andar publica logo.
- Inclui os interruptores de diagnóstico da 0.31.5 (`DiagThreadsOff`, `DiagInputSink`).

## v0.31.4
- Três interruptores de diagnóstico no `.ini` (secção 9), todos a `1` = comportamento normal, para descobrir conflitos com outros mods: `HookConditionTable` (desvio na tabela de condições), `DotPrewarm` (pré-carga do ponto `.swf`) e `ExternalLink` (conversa com o Coeus e o LockOn.dll). Exigem reiniciar o jogo.
- 0.31.5: mais dois interruptores de diagnóstico no `.ini` (secção 9): `DiagThreadsOff` (soma das threads que NÃO são criadas: 1 giro, 2 movimento, 4 hold, 8 dmk, 16 ambiente, 32 salto, 64 timeBeginPeriod) e `DiagInputSink` (0 = não regista o receptor de input). Os valores por defeito são o comportamento normal. Servem para localizar o conflito com o Coeus.
- Os nomes dos menus extra (`MenuBlocksInput`) são criados uma só vez e de forma segura entre threads.
- O fecho automático do diário/MCM já não pode lançar várias threads em paralelo (a marca de ocupado só é libertada quando a thread acaba).

## v0.31.3
- **`Keytrace.esp` próprio** (no pacote, `Data/Keytrace.esp`): os 4 efeitos 801 a 804 que os packs DAR/OAR testam com `HasMagicEffect`, **sem condições e sem feitiços**. Quem responde é a DLL, por isso os efeitos nunca ficam ativos. Substitui o `Keytrace.esp` original: com o original os menus (Ordinator, lockpick) ficavam sem resposta no teste do autor. Tem de carregar **no lugar** do original (mesmos FormIDs locais 000801..000804, os packs continuam a funcionar).
- A primeira puxada de arco com o lock já não tem uma paragem de ~360 ms: a definição INI da inclinação da flecha é procurada na tabela de definições do jogo (`GetINISetting` do SKSE) em vez de percorrer 32 MB de memória.

## v0.31.2
- O ponto do lock (`.swf`) é pré-carregado ao carregar o save, escondido, em vez de no primeiro lock (parava a thread do lock uns 420 ms).
- Diagnóstico (sem mudar comportamento): com o arco puxado e o lock ligado, o log escreve `holdtrace:` a cada 100 ms para medir a tremedeira ligeira.

## v0.31.1
- Arco com lock: a correção da inclinação da câmera deixa de acumular até ao máximo (63°); só corrige enquanto a câmera responde, com limite de 8° em relação ao início do puxão.
- Sensores de parede só valem depois da 1ª medição (corrige o idle da parede segundos depois de carregar o save); globais do `SoftTargetEnv.esp` gravados no save são postos a zero ao carregar, desligar e reparar.
- Cache do scan do OAR na pasta do mod (ao lado da DLL; o pacote traz o ficheiro vazio).

## v0.31.0
- Instinto removido por completo (código, aba do MCM, chaves do ini, shaders e feitiços do ESP); passa a mod independente.
- Cache do scan do OAR (sem o pico de CPU em cada carregamento).
- `SoftTarget.esp` só com a quest do MCM.
- Mantém tudo da v0.30.0 (interruptor geral / Reparar, pausa nos menus, dispositivo, MCM por cliques).

## Histórico
- v0.30.0: interruptor geral e reparar, `MenuFreeze`, `InputDevice`, listas do MCM como linhas de clique.
- v0.29.x: Instinto (removido na 0.31.0).

Licença: GPL-3.0.
