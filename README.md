# Dragonborn Unleashed

Projeto para Skyrim Legendary Edition 1.9.32, SKSE 1.7.3, Win32.

## Estado 0.1.0-dev

Esta entrega contém a base SoftTarget LE com identidade Dragonborn Unleashed, configuração INI própria e menu KHA-OS. O código de origem mantém os nomes internos SoftTarget para preservar a compatibilidade das interfaces existentes. O pacote mantém Keytrace.esp e SoftTargetEnv.esp para os packs de animação existentes.

O menu inclui navegação por teclado, rato e comando XInput. No comando, a cruz direcional seleciona ou altera valores, A ativa, B fecha e LB/RB muda de separador. A navegação foi implementada e ainda precisa de testes no jogo.

O INI novo é procurado junto da DLL. Se estiver ausente, o plugin tenta copiar SoftTargetLE.ini do mesmo diretório sem substituir um INI existente.

## Compilação

Colocar esta pasta na raiz do repositório GitHub. Em Actions, executar **Dragonborn Unleashed LE**. O workflow usa Windows, MSBuild v143 e o código do SKSE LE 1.7.3. O artefacto previsto é `DragonbornUnleashed-LE-KHAOS`. O log é publicado separadamente quando disponível.

A compilação ainda não foi executada no GitHub. Não instalar a base juntamente com o SoftTarget original. Guardar uma cópia do perfil MO2 antes de testar.

## Integração pendente

Consultar [o plano](INTEGRATION.md). O comportamento atual da base ainda não foi migrado para um único escritor de câmara e corpo. A renomeação por si só não elimina conflitos de ordem no MO2.

## Licenças

O código base inclui `softtarget-le/LICENSE`. Preservar os avisos dos autores. Verificar as condições de redistribuição de cada componente antes de incorporar código ou assets de terceiros. Os projetos de natação fornecidos incluem licenças AGPL; a sua incorporação pode impor obrigações adicionais à distribuição do conjunto.
