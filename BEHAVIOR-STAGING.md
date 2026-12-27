# Preparação local do behavior

Os assets de terceiros permanecem locais. A build da DLL no GitHub não inclui os ficheiros de animação nem o ESP do MCO.

O script `tools/Prepare-BehaviorStage.ps1` prepara uma pasta nova com uma única patch Nemesis, identificada por `dblu`. Copia os recursos do MCO LE e integra os nós do patch TDM de cavalo. Preserva o ESP original do MCO enquanto a consolidação de ESP estiver pendente.

```powershell
& ./tools/Prepare-BehaviorStage.ps1 -McoRoot '<pasta MCO LE>' -NemesisRoot '<pasta do mod Nemesis>' -HorsePatchArchive '<ZIP TDM>' -OutputRoot '<nova pasta de saída>'
& ./tools/Test-BehaviorBaseline.ps1 -StageRoot '<pasta de saída>' -NemesisRoot '<pasta do mod Nemesis>' -OutputRoot '<nova pasta de validação>'
```

A validação usa `hkxcmd.exe` do Nemesis para comparar os nós originais com o cache LE. A saída inclui XML e um relatório JSON. As dimensões dos arrays de nomes de animação podem mudar na patch e são ignoradas nessa comparação.

Para testar, usar um perfil MO2 separado. Desativar as patches originais MCO/TDM quando a patch `dblu` estiver ativa. Gerar o behavior no Nemesis e verificar o log antes de iniciar o jogo. O procedimento não altera o diretório instalado do Nemesis.

Os comportamentos de runtime Horsepower e os controlos Vanilla Plus ainda precisam de adaptação C++ para LE. A validação dos nós não substitui a geração no Nemesis nem os testes no jogo.
