# Plano de integração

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
