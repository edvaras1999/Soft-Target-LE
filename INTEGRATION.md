# Plano de integração

## Revisão após teste MCO

O modo `McoPassThrough` ignora as teclas extra do SoftTarget. O lock e a assistência de câmara continuam a funcionar durante o combate. O modo não modifica os eventos normais dos botões de ataque.

O perfil automático integrado consulta agora a configuração de movimento do COEUS para os estados de arma guardada e na mão. O menu separa as opções existentes por função.

Vanilla Plus ainda não foi portado para o runtime LE. O patch local de cavalo contém apenas a preparação TDM, sem o runtime Horsepower A/C. A geração Nemesis continua por validar.

## Assets MCO LE recebidos

O MCO LE 1.6.0.6 e o cache Nemesis foram examinados. Foram preparados localmente 197 HKX de 32 bits e uma patch `dblu` com os nós do MCO e os cinco nós do patch TDM de cavalo. A comparação com o cache LE confirmou os 37 nós originais examinados, sem nós em falta. Há 28 nós novos em `1hm_behavior`.

O resultado está em preparação. Consultar [a preparação do behavior](BEHAVIOR-STAGING.md). Ainda falta gerar e testar o behavior no Nemesis, adaptar Horsepower A e portar os controlos Vanilla Plus para LE. O ESP original do MCO permanece como dependência temporária.

## Estado 0.3.0-dev

O menu usa a página Nordic do KHA-OS 6.1. O movimento e a câmara do COEUS foram adaptados como módulo experimental da mesma DLL. A instalação dos ganchos depende de `[CoeusIntegration] Enabled=1` no INI e requer reinício do jogo para alterar.

Desativar Coeus.dll no MO2. O módulo não ativa o lock, TK Dodge nem o menu ImGui do COEUS. O log indica se os ganchos foram instalados. A integração ainda precisa de testes no Skyrim LE, sobretudo nas transições de câmara e no lock.

Horsepower A/C e os controlos Vanilla Plus/MCO continuam pendentes nesta entrega. A adaptação de código SE e os assets LE precisam de validação própria.

## Base

1. Confirmar a build Win32 e o carregamento do plugin LE.
2. Consolidar a propriedade da câmara e do corpo numa única rotina por frame. Inventariar as escritas existentes antes de alterar os caminhos Normal e FreeCam.
3. Integrar apenas o movimento útil do COEUS Build 38. Excluir o lock, TK Dodge e o menu do COEUS.
4. Validar arco, magia, personagem parado, diálogo, cavalo e natação. Retirar a dependência do COEUS apenas após validar os caminhos substituídos.

## Grupos recebidos

| Grupo | Seleção | Trabalho pendente |
| --- | --- | --- |
| Cavalo | Horsepower A e C | Correções de runtime; avaliar o patch TDM do arco a cavalo após integrar o movimento. |
| Controlos | Vanilla Plus Controls | Portar os controlos selecionados para LE, respeitando MCO-DXP e as animações convertidas. Evitar duplicar movimento e lock. |
| Natação | Svimex e Simple Diving System | Harmonizar estado de mergulho, entradas e câmara com o controlador central. |
| Primeira pessoa | FP Inertia | Avaliar efeitos de inércia e compatibilidade com FreeCam e estados especiais. |

Os SRC SE/AE usam interfaces de 64 bits. A adaptação para LE exige equivalentes e validação por versão, incluindo estruturas e eventos de animação. Os assets HKX convertidos e os ficheiros finais de behavior ainda não foram fornecidos como um conjunto LE validado.

## Behavior e ESP

Inventariar eventos e variáveis dos mods antes de gerar um único resultado Nemesis. Verificar referências OAR/DAR e os identificadores das formas antes de consolidar os ESP. Por enquanto, Keytrace e SoftTargetEnv mantêm os nomes originais. O ESP próprio consolidado ainda não foi criado.

## Validação

Testar primeiro com apenas o plugin novo. Registar o resultado em Normal e FreeCam, com teclado/rato e comando. Depois adicionar cada módulo individualmente. Validar a navegação do menu, gravação de INI, troca de alvo, transições de câmara e compatibilidade MCO antes de publicar um pacote integrado.
