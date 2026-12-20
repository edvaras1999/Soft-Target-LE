# SoftTarget LE

Plugin SKSE **sin scripts Papyrus en el juego** para Skyrim LE 1.9.32 + SKSE 1.7.3, con menú MCM de SkyUI.
Versión actual: **0.33.2** (fase 1). Idioma del menú: inglés / portugués (se cambia en el MCM).
Versión en portugués: [README.pt.md](README.pt.md).

## Qué hace
- **Lock-On propio** (sustituye a Simple Lock-On; no usar los dos a la vez). Tecla F, M3 para cambiar de objetivo, R3 en el mando. Apunta al cuerpo completo del objetivo (no solo al centro), cambio por "flick" del ratón, siguiente objetivo automático al morir el actual, modo *Sniper* para objetivos lejanos, regla de línea de visión (el lock se suelta si el objetivo queda tras una pared).
- **SoftTarget** (perfil FreeCam / Coeus): el cuerpo gira solo hacia el enemigo más cercano al atacar; solo en tercera persona, cuerpo a cuerpo y magia.
- **Predicción de proyectiles** (arco, magia) y ayuda de disparo, solo con el lock activo.
- **Dos perfiles**: *Normal* (lock duro, la cámara queda fija en el objetivo; zoom y cambio de vista nunca se bloquean) y *FreeCam / Coeus* (cámara siempre libre con el ratón, cuerpo fijado al objetivo, WASD relativo a la pantalla). El perfil se elige solo leyendo `Coeus.ini` (Unsheathed activo = FreeCam) o a mano.
- **Sensores de entorno estilo RaySense**: miden suelo, pared, borde, obstáculo y viga y los escriben en variables globales (`SoftTargetEnv.esp`) que los packs de animación **OAR** pueden usar como condiciones. Un escaneo de demanda lee los `config.json` de OAR y solo corren los sensores que alguna animación usa; desde la 0.31.0 el resultado de ese escaneo se guarda en caché (archivo `SoftTargetLE_oar.cache`, junto a la DLL, en la carpeta del mod) y los archivos solo se releen si cambió alguno.
- **Ayuda en vigas y bordes** (alineación automática, salto guiado, protección de borde), variables de animación **DMK** y máscara **Keytrace**.
- **Interruptor general y Reparar** en el MCM: apaga el mod y devuelve cámara, movimiento, altura de salto y sensores al juego al instante, sin guardar ni recargar.
- **Pausa en menús**: con un menú abierto (fuera de combate) el mod se detiene y devuelve todo al juego; el lock nunca se suelta; en combate los menús rápidos no lo detienen. Cada apertura/cierre queda en el log.
- **Dispositivo de entrada**: automático (primer botón pulsado tras cargar la partida), teclado y ratón, o mando; el otro dispositivo queda sin efecto.
- Todas las listas del MCM son filas de clic (sin ventanas); modo básico / avanzado.

## Requisitos
- Skyrim LE 1.9.32, SKSE 1.7.3, SkyUI (MCM).
- Opcionales: **Coeus** (perfil FreeCam), **Open Animation Replacer** y packs que usen las variables `SoftTargetEnv.esp`, DMK/BDI (`SoftTarget_BDI.json`), `Keytrace.esp`.
- Probado con Mod Organizer 2.

## Instalación (MO2)
1. Instalar el paquete `SoftTargetLE-instalacion` (carpeta `Data`) como un mod nuevo.
2. Activar `SoftTarget.esp` (solo contiene la quest del menú; ya no hay shaders ni hechizos).
3. Si se actualiza desde una versión anterior: **reemplazar `SoftTargetLE.ini` por completo** y borrar la carpeta `Textures\Effects\Gradients\SoftTarget_*.dds` (era del Instinto, ya no se usa).
4. En el juego: Menú > MCM > SoftTarget.

## Compilar
Pestaña **Actions** > "Build SoftTarget LE" > Run workflow (también corre en cada envío). Se descarga el artefacto **SoftTargetLE-instalacion**.

## Estructura del repositorio
- `softtarget-le/` código C++ (la DLL) · `papyrus/src/` scripts del menú (solo el MCM) · `papyrus/stubs/` stubs para el compilador
- `dist/Data/` todo lo que entra tal cual en el paquete (ini, esp, json de BDI...)
- `tools/make_softtarget_esp.py` genera `SoftTarget.esp` sin Creation Kit
- `.github/workflows/build.yml` compilación única (DLL + Papyrus + paquete)

## Log y diagnóstico
`Documentos\My Games\Skyrim\SKSE\SoftTargetLE.log`. Con `FrameTimeLog=1` cada 10 s trae el tiempo de frame y el consumo del mod. Caché del escaneo de OAR: `SoftTargetLE_oar.cache` junto a la DLL (`Data\SKSE\Plugins`); el paquete trae el archivo vacío para que MO2 lo guarde en la carpeta del mod. Se puede vaciar sin problema.

## API para otros plugins
La DLL exporta `SoftTarget_GetLockedFormID` y `SoftTarget_GetAssistFormID` (FormID del objetivo del lock y del objetivo de ayuda). La documentación de la API y de los sensores RaySense (para aplicarlos directamente en Themis OAR) se entregará en un documento aparte.

## Cambios de la 0.33.2

- **Dos paquetes** desde el mismo código (el workflow genera ambos): `SoftTargetLE-KHAOS-instalacion` (menú KHA-OS, sin Papyrus ni MCM ni `SoftTarget.esp`) y `SoftTargetLE-MCM-instalacion` (menú MCM, scripts y `SoftTarget.esp`, sin exports `KHAOS_*`). Usar solo uno. La primera línea del log indica el paquete.
- **Un único ítem de perfil** en el menú KHA-OS: Automático / Normal / FreeCam. Escribe `ProfileAuto` y `ProfileMode` de forma coherente (antes, con el automático activo, elegir Normal no tenía efecto y el menú no avisaba). El MCM sigue como estaba.
- El log dice **qué claves del ini cambian** en cada recarga (`config changed: clave antes -> después`) y por qué se eligió el perfil activo.

## Cambios de la 0.33.1

- Solo diagnóstico: con `Verbose=1` y el arco tensado con lock, el log trae líneas `bowpitch:` (inclinación pedida y real, distancia y altura de la cámara) para corregir la inclinación vertical con el arco.

## Cambios de la 0.33.0

- **Prioridad de objetivo con F** (`LockPriority`, menú KHA-OS > Lock / Mira): 0 = el más cercano a la mira (como antes), 1 = el más cercano a ti, 2 = quien te atacó hace poco, 3 = **automático por combate**.
- **Modo automático por combate:** el lock pasa solo a quien golpeas o a quien te golpea (evento de golpe del juego, sin Papyrus). Pausa mínima entre cambios (`LockAutoSwitchGapMs`, 1500 ms), respeta un cambio manual reciente, ignora aliados, muertos y seguidores. `LockAutoStart=1` hace que también fije solo al entrar en combate; al soltar el lock con la tecla no vuelve a fijar durante `LockAutoReleaseMs` (3000 ms).
- **Último objetivo:** si la mira no tiene a nadie, F vuelve al último objetivo perdido hace menos de `LockLastTargetMs` (3000 ms), si sigue vivo, visible y al alcance.
- **Parada suave de la cámara** (`LockSoftReleaseMs`, 250 ms, solo perfil Normal): al morir el objetivo, quedar tras una pared o muy lejos, la cámara frena en vez de pararse de golpe. El FreeCam no se toca.
- **Aviso de alcance:** el punto (aspectos 0 y 1) parpadea al acercarte al límite de distancia o al perder la visión (`LockRangeWarn`, `LockRangeWarnPercent`).
- Logs nuevos de Edge (guardia activa de nuevo) y Wall Lean (espera, publicado, bloqueado, puertas).
- Nota de compilación: se añade `GameEvents.cpp` del SKSE al proyecto (evento de golpe).

## Cambios de la 0.32.2
- **Riel de la viga**: la zona sin corrección de la 0.32.0/0.32.1 era mayor que las vigas finas y el jugador solo era atraído cuando ya se salía. Ahora es proporcional al ancho (25 % de la semianchura, mínimo 1,5), con histéresis y velocidad de giro limitada a 0,8 rad/s. Valores por defecto: `BeamRailMaxDegrees=14`, `BeamRailSmoothMs=250`. El log trae una línea por segundo en el riel.
- **Punto en pantalla**: desaparece al instante cuando el objetivo muere o se pierde (solo la tecla del lock conserva la animación de salida, ahora de 300 ms); no se muestra sobre un objetivo que muere; la actualización del punto no queda bloqueada por una tarea pendiente más de 200 ms.
- Corregido en la 0.32.1: el receptor de input no se registraba porque `DiagInputSink` se leía antes del `.ini`.

## Cambios de la 0.32.0
- **Menú KHA-OS**: la DLL exporta la API v2 de KHA-OS (`KHAOS_Query`, `KHAOS_SetHosted`, `KHAOS_ToggleMenu`, `KHAOS_IsMenuOpen`, `KHAOS_RenderFrame`, `KHAOS_ProcessWndProc`). Categoría "Gameplay" (nombre provisional). Seis pestañas (General, Lock/Puntería, Arco, RaySense, Punto, Diagnóstico) en inglés, portugués y español (`Language` 0/1/2). Escribe en `SoftTargetLE.ini`, que el mod relee solo. Con el menú abierto el mod no lee ni escribe en el juego. El MCM de SkyUI no cambió.
- **Correr (Shift + andar)** iniciado en estado normal, fuera de cualquier animación RaySense, ignora Beam y Edge hasta soltar. Si ya estabas en una animación (viga, borde, salto), continúa. Saltar también suelta.
- **Edge**: el EdgeGuard se suelta tras `EdgeReleaseMs` (400) empujando contra la caída y sigue suelto mientras empujas (vuelve 0,5 s después).
- **Beam**: menos zigzag en el riel (zona muerta con mínimo de 5 unidades e histéresis, inclinación máxima `BeamRailMaxDegrees`=10, suavizado `BeamRailSmoothMs`=350, rumbo limitado a 0,5 rad/s, línea de la viga filtrada al 20 %).
- **Wall Lean**: solo se publica tras `WallLeanDelayMs` (2500 ms) quieto junto a la pared; las puertas no cuentan; con diálogo o control de la IA el tiempo se reinicia. Al andar se publica enseguida.
- Incluye los interruptores de diagnóstico de la 0.31.5 (`DiagThreadsOff`, `DiagInputSink`).

## Cambios de la 0.31.4
- Tres interruptores de diagnóstico en el `.ini` (sección 9), todos a `1` = comportamiento normal, para localizar conflictos con otros mods: `HookConditionTable` (desvío en la tabla de condiciones), `DotPrewarm` (precarga del punto `.swf`) y `ExternalLink` (comunicación con Coeus y LockOn.dll). Requieren reiniciar el juego.
- 0.31.5: dos interruptores de diagnóstico más en el `.ini` (sección 9): `DiagThreadsOff` (suma de hilos que NO se crean: 1 giro, 2 movimiento, 4 hold, 8 dmk, 16 entorno, 32 salto, 64 timeBeginPeriod) y `DiagInputSink` (0 = no registrar el receptor de input). Valores por defecto = comportamiento normal. Sirven para localizar el conflicto con Coeus.
- Los nombres de los menús extra (`MenuBlocksInput`) se crean una sola vez y de forma segura entre hilos.
- El cierre automático del diario/MCM ya no puede lanzar varios hilos en paralelo (la marca de ocupado se libera al terminar el hilo).

## Cambios de la 0.31.3
- **`Keytrace.esp` propio** (en el paquete, `Data/Keytrace.esp`): los 4 efectos 801 a 804 que usan los packs DAR/OAR con `HasMagicEffect`, **sin condiciones y sin hechizos**. Es quien responde la DLL, por lo que los efectos nunca se activan. Sustituye al `Keytrace.esp` original: con el original, los menús (Ordinator, ganzúa) quedaban sin respuesta en la prueba del autor. Debe cargarse **en lugar** del original (misma FormID local 000801..000804, los packs siguen funcionando).
- La primera vez que se tensa el arco con el lock ya no hay una parada de unos 360 ms: la definición INI de la inclinación de la flecha se busca en la tabla de ajustes del juego (`GetINISetting` de SKSE) en vez de recorrer 32 MB de memoria.

## Cambios de la 0.31.2
- El punto del lock (`.swf`) se precarga al cargar la partida, escondido, en lugar de en el primer lock (antes paraba el hilo del lock unos 420 ms).
- Diagnóstico (no cambia el comportamiento): con el arco tirado y el lock activo, el log escribe cada 100 ms `holdtrace:` (error de yaw, cámara, cuerpo, distancia, tiempo entre vueltas del hilo y tiempo de frame), para medir el pequeño temblor.

## Cambios de la 0.31.1
- Arco con lock: la corrección de la inclinación de la cámara ya no se acumula hasta el máximo (63°). Solo corrige mientras la cámara responde, con un límite de 8° respecto al inicio del tiro; al soltar, vuelve sola.
- Los sensores de pared solo valen tras la primera medición (antes, al cargar la partida leían 0 = "pegado a la pared" y activaban el idle de pared unos segundos). Los globales de `SoftTargetEnv.esp` guardados en la partida se ponen a cero al cargar, al apagar y al reparar (incluidos los `Cover_X_to_Y`).
- La caché del escaneo de OAR pasa a la carpeta del mod (junto a la DLL).

## Cambios de la 0.31.0
- Se elimina por completo el Instinto (código, pestaña del MCM, claves del ini, shaders y hechizos del ESP). Pasará a ser un mod independiente.
- Caché del escaneo de OAR (evita el pico de CPU al cargar cada partida).
- `SoftTarget.esp` vuelve a contener solo la quest del MCM.
- Se mantienen todas las funciones de la 0.30.0 (interruptor general / Reparar, pausa en menús, dispositivo de entrada, MCM por clics).

## Créditos
Inspirado en True Directional Movement, Coeus (Deno), Simple Lock-On y BeamWalking. Licencia: GPL-3.0.
