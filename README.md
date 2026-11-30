# SoftTarget LE

Plugin SKSE sem scripts para Skyrim LE 1.9.32 + SKSE 1.7.3 (menu SkyUI/MCM).
Lock-On proprio, SoftTarget (giro automatico, so no perfil FreeCam/Coeus), previsao de disparo e sensores do ambiente (RaySense).

## Compilar
Aba **Actions** > "Build SoftTarget LE" > Run workflow (corre tambem a cada envio).
Baixe o artefacto **SoftTargetLE-instalacao**: pasta `Data` pronta para instalar com o MO2.

## Estrutura do repositorio
- `softtarget-le/` codigo C++ (DLL)
- `papyrus/src/` scripts do menu; `papyrus/stubs/` stubs para o compilador
- `dist/Data/` tudo o que entra tal e qual no pacote (ini, esp, interface, json do BDI)
- `.github/workflows/build.yml` build unico (DLL + Papyrus + pacote)

Licenca: GPL-3.0.
