> **Archival note (IDS-Bolt 1.1.0 launch package):** This document preserves the original 1.0.0 red-team analysis and benchmark evidence as historical context. For 1.1.0 changes (GlobalId failures, failure limits, SARIF 2.1.0, Windows 64-bit file I/O + `--max-mb`, CSV/HTML/JSON browser exports, static SEO site, CI workflows) and the current verification, see `README.md` and `LAUNCH_READY_REPORT.md`.

# 03 — Red Team hostil y veredicto (Fase 3)

**Fecha del veredicto:** 2026-12-21 (reloj real; `date +%s` ≈ 1797867629, ELAPSED ≈ 24.584 s / 6,83 h).  
**Objeto:** `mvp_shock_01_ids_bolt/` (IDS-Bolt 1.0.0), candidato C1 del ranking de Fase 2.  
**Regla:** Red-Team hostil sobre evidencia ejecutada, no sobre intenciones. Puntuación 0–100 con la rúbrica de Fase 2 (dolor 25, shock 25, foso 20, canal 15, economía 15). Umbrales: **TRUE_SHOCK ≥ 90**, **CONDITIONAL 85–89**, **NO_SHOCK < 85**. Si el candidato baja de 85 y ELAPSED < 28.800 s, el plan manda pivotar a C8; si no, se documenta la autopsia.

---

## 3.1 Resumen ejecutivo

| Pregunta del Red-Team | Respuesta honesta |
|---|---|
| ¿El shock de velocidad es real? | **Sí en CLI/CI/navegador** (10,8×–22,6× CLI; 18,5× en `./demo_30s.sh`; 181 ms en pestaña para 49 MB). **No en todos los modos**: IfcTester en proceso sobre el IDS realista de 4 specs baja a **6,55×**. |
| ¿El shock de correctitud es real? | **Sí y es el argumento más fuerte**: 334/334 vs 312/334 en la suite oficial; holdout 18/18 vs 10/18; inválidos 3/3 vs 2/3; 35/35 ficheros reales externos con 1.330 comparaciones spec sin discrepancias. |
| ¿Es un wrapper? | **No.** 3.081 líneas C++17 propias + 1.716 de tablas IFC, parser STEP zero-copy, evaluador IDS, ABI WASM, sin dependencias de terceros en el ejecutable. |
| ¿Se ha probado en navegador de verdad? | **Sí.** Chrome 159 stock sobre `file://`, flujo de usuario completo con Schependomlaan 49 MB + 38 specs: **180,9 ms** en pestaña, 18/38 PASS, **una sola petición de red (el HTML)**, 0 errores de consola. |
| ¿Hay disposición a pagar demostrada? | **No.** No se ha hablado con ningún comprador ni ejecutado el test de 48 h. IfcTester es gratis y Solibri ya está en los escritorios. Es el mayor riesgo de negocio. |
| ¿Aguanta 6–12 meses? | **Parcialmente.** El foso es de ingeniería y conformidad, no de datos ni de red; IfcOpenShell/buildingSMART podrían reducir la ventana. |
| ¿Puntuación final? | **86/100 — CONDITIONAL_85_89.** Baja de 90 a 86 por velocidad in-process no universal, foso replicable, canal sin activar y WTP sin validar. No alcanza TRUE_SHOCK. |

---

## 3.2 Ataques hostiles (intento de destruir el candidato)

### A1 — «La velocidad es solo el arranque de Python; tu benchmark está cocinado»

**Ataque:** «IfcTester tarda 2,7 s sobre 49 MB, pero 1,1 s es importar Python/ifcopenshell. En proceso, tu ventaja desaparece. Además solo mides en un Apple M2 y con 5 repeticiones.»

**Prueba ejecutada:** benchmark hostil con 5 repeticiones CLI y 3 in-process; IfcTester como librería ya importada, IDS-Bolt arrancando proceso nuevo (`benchmarks/results.csv`, `benchmarks/logs/hostile/results_raw.json`).

| Par | CLI (Bolt vs IfcTester) | IfcTester in-process vs Bolt | Veredicto |
|---|---|---|---|
| 38 specs / Schependomlaan 49 MB | **17,91×** | **10,43×** (1,565 s vs 0,150 s) | Aguanta |
| 4 specs realistas / Schependomlaan | **10,80×** | **6,55×** (1,080 s vs 0,165 s) | **Cae por debajo de 10×** |
| 4 specs realistas / Chesapeake 26 MB IFC4X3 | **22,55×** | **11,68×** (1,854 s vs 0,159 s) | Aguanta |
| 2 specs entity-free / Schependomlaan | **13,19×** | **8,52×** (1,327 s vs 0,156 s) | Cae por debajo de 10× |

**Resultado:** **parcialmente confirmado.** El titular «10×–23×» solo es cierto CLI-contra-CLI; en el caso realista de 4 specs, in-process es 6,55×. El coste dominante de IDS-Bolt es su propio parseo STEP (~115–135 ms para 49 MB), no el arranque de Python.

**Impacto:** shock −2 (24→22). El «shock de 30 s» no puede venderse solo como velocidad universal; se sostiene por la combinación velocidad CLI/navegador + correctitud. No se encontró evidencia de cherry-picking: los 4 pares y los 35 ficheros OOS están reportados.

---

### A2 — «Tu correctitud es autoengaño: la suite oficial no es una auditoría independiente»

**Ataque:** «Pasar los 334 casos oficiales solo demuestra que implementaste el test que buildingSMART publicó. IfcTester también los usa; además el corpus sucio lo escribiste tú. ¿Dónde está la comparación con Solibri o xBIM?»

**Prueba ejecutada:**
- Los 334 casos se descargaron del repo oficial `buildingSMART/IDS` (no se editaron); IDS-Bolt **334/334**, IfcTester 0.9.0 **312/334** con 21 discrepancias + 1 `AttributeError` (`benchmarks/idsbolt_official_suite.json`, `benchmarks/ifctester_official_suite.json`). Las 21 discrepancias de IfcTester incluyen 14 de tolerancia oficial `ε=1e-6`, 3 de enteros-como-decimales, 2 de `<pattern>` como OR, 1 atributo opcional nulo y 1 opcionalidad combinada.
- Corpus sucio: 49 casos (28 dev + 21 holdout) bloqueados en `CORPUS_LOCK.sha256`; holdout **18/18** vs acuerdo pleno de IfcTester en 10/18; inválidos **3/3** vs 2/3; `h04` reproduce el fallo IFC2X3 de IfcTester y `h21` documenta la política last-wins en IDs duplicados.
- Out-of-sample: 35 ficheros reales de `buildingSMART/Sample-Test-Files` (IFC2X3/IFC4/IFC4X3) × IDS fusionado de 38 specs → **35/35** parseados, **1.330/1.330** comparaciones spec (veredicto + applicable + failed) sin discrepancias, 0 errores de IfcTester; 0,439 s vs 15,475 s (`benchmarks/samples_oos.json`).

**Resultado:** **aguanta con reservas.** No hay auditoría humana línea a línea ni comparación con Solibri/xBIM; el corpus sucio y el holdout son del mismo agente. La suite oficial es un oráculo externo real, no una invención propia, y los 35 ficheros OOS son la mejor evidencia de no-overfitting, pero no sustituyen una auditoría de terceros.

**Impacto:** refuerza el shock; foso −1 (18→17) por dependencia de un oráculo público replicable.

---

### A3 — «El holdout no es ciego: lo viste mientras programabas»

**Ataque:** «Tú escribiste los 49 casos, el oráculo `expected.json` y el motor. Un holdout escrito por el mismo agente no es un holdout.»

**Prueba ejecutada:** el manifiesto separa 28 dev / 21 holdout; el oráculo se redactó desde la especificación y se contrastó con IfcTester; `verify.py` (stdlib, sin dependencias) comprueba 148 ficheros del lock, 2 pasadas deterministas idénticas (digest `b1431879c6df46ce…`), 34/34 mutaciones adversarias rechazadas, 6/6 tamper-tests del oráculo detectados y 0 huérfanos (`mvp_shock_01_ids_bolt/verify_logs/verify_report.txt`). Durante esta fase el verificador tuvo un falso positivo al ejecutarse en paralelo con `demo_30s.sh` (contaba el `idsbolt` legítimo del demo como huérfano); se corrigió para contar solo huérfanos reales (PPID 1) o hijos directos del verificador y se volvió a ejecutar en solitario: **PASS**.

**Resultado:** **parcialmente confirmado.** El lock y las mutaciones demuestran reproducibilidad e integridad, no independencia cognitiva. Los 35 ficheros OOS externos mitigan parcialmente el sesgo.

**Impacto:** no cambia la puntuación por sí solo; refuerza la necesidad de un corpus ciego de terceros antes de TRUE_SHOCK.

---

### A4 — «IfcTester es gratis y Solibri ya está en el escritorio: nadie va a pagar»

**Ataque:** «El dolor existe, pero el comprador BIM no instala un CLI. Solibri Advanced cuesta 2.109 €/año y ya incluye IDS; IfcOpenShell es gratis. Tu Pro es una tabla de features que no existe. ¿Quién paga y por qué?»

**Prueba/evidencia:** el dolor está documentado (Solibri Advanced 2.109 €/año; IFCLint desde 159 €; caso BIM Corner de 140 modelos y dos semanas de limpieza; issue de 20 min para 20 MB). El producto vendible hoy es el CLI/WASM gratis; el Pro (HTML de marca, SARIF, plantillas CI, soporte) está **previsto, no implementado**; no hay cartas de intención, precios probados ni test de 48 h ejecutado. El modelo free vs Pro está en `README.md`.

**Resultado:** **confirmado como riesgo no resuelto.** El argumento de defensa (validación por commit, lote de 140 modelos, privacidad de modelos sensibles, soporte en CI) es plausible, no está validado con dinero.

**Impacto:** canal −1 (11→10); economía se mantiene en 14 por coste marginal ~0 € real (un binario de 582 KB y un HTML de 1,05 MB; nada que alojar), aunque el coste de soporte/SLA y portabilidad no es cero. El dolor se mantiene en 23 porque el impuesto está documentado independientemente de la disposición a pagar.

---

### A5 — «El motor fallará en facetas raras, IFC4X3, duplicados o regex malicioso»

**Ataque:** «IDS 1.0 tiene XSD con `totalDigits`, `fractionDigits`, `whiteSpace`; IFC4X3 tiene herencia compleja de clasificaciones; los IDs duplicados no son estándar; un regex catastrófico puede colgar el proceso. Un solo falso veredicto en una entrega destruye la confianza.»

**Pruebas ejecutadas:**
- Fuzz determinista sobre IFC/IDS/ambos: 600 + 5.000 + 10.000 + 5.000 (seed 909090, binario final) = **20.600** entradas mutadas, 0 violaciones; 1.500 adicionales bajo ASan+UBSan, 0 violaciones = **22.100** (`benchmarks/fuzz*.json`).
- ASan+UBSan: **334/334** suite oficial sin diagnósticos y mismo exit code que producción; **49/49** corpus sucio sin diagnósticos, mismo rc y JSON byte-idéntico (`benchmarks/sanitizer_report.json`).
- Sondas de seguridad (`tools/security_probe.py`, `benchmarks/security_report.json`): **10/10 PASS** — XXE con `SYSTEM "file:///etc/passwd"` no filtra contenido (el DOCTYPE se ignora, no se resuelven entidades); billion-laughs sin expansión (3 ms); XML con profundidad 300 → exit 2; lista STEP anidada 300 → exit 2; `#10000001` → exit 2; IFC/IDS vacíos y binario → exit 2; regex `(a+)+$` sobre 32 `a`+`b` → 5 ms; IFC truncado → exit 2.
- Limitaciones admitidas: `totalDigits`/`fractionDigits`/`whiteSpace` se aceptan pero no se aplican (igual que IfcTester 0.9.0); IDs duplicados last-wins con warning (difiere de ifcopenshell en `h21`); herencia compleja de clasificaciones IFC4X3 y clasificaciones sobre materiales requieren más casos reales; el regex ECMAScript no tiene timeout explícito (solo se probó el patrón clásico `(a+)+$`).

**Resultado:** **parcialmente confirmado.** Los bugs reales que encontró el fuzz (SIGBUS con entidad desconocida, JSON inválido con bytes no-UTF8, mensaje distinto en IFC vacío bajo WASI) se corrigieron antes de los runs finales. Queda riesgo residual en facetas XSD exóticas y regex no acotado.

**Impacto:** foso −1 (18→17); documentado como limitación honesta en README y benchmark.

---

### A6 — «El WASM/navegador es demo-ware: no pruebas el flujo real ni el modo offline»

**Ataque:** «Un `index.html` que llama a una función en Node no es producto. ¿Funciona con doble clic, sin servidor, sin red, con un modelo de 49 MB? ¿O es otra promesa de ‘local/browser’ sin empaquetar?»

**Pruebas ejecutadas:**
- WASI CLI (`idsbolt.wasm`, 799 KB): suite oficial **334/334** (187/187 positivos, 147/147 negativos) en Node; corpus sucio **49/49** con exit code y JSON byte-idénticos al nativo (`benchmarks/wasm_conformance.json`).
- API reactor (`idsbolt_api.wasm`, 753 KB): **49/49** byte-idéntico en Node; Schependomlaan 49 MB + 38 specs en memoria **159,1 ms** de mediana (158,9–162,0 ms) (`tools/test_wasm_api.mjs`).
- **Chrome 159 stock, `file://` directo, sin servidor** (`tools/cdp_web_file_test.mjs`, `benchmarks/web_ui_file_chrome.json`, captura `benchmarks/logs/web_ui_file_chrome.png`): muestra PASS 4,4 ms, FAIL 0,7 ms; fichero real IFC4 (371 entidades) + 38 specs 8,0 ms (19/38 PASS); **Schependomlaan 49 MB + 38 specs 180,9 ms en pestaña** (634 ms incluyendo lectura del fichero), 18/38 PASS, 714.485 entidades; **1 sola petición de red: el propio HTML**, 0 errores de consola.
- El HTML standalone (1,05 MB) embebe el WASM en base64; `index.html` + `idsbolt_api.wasm` sirven para HTTP local.

**Resultado:** **aguanta.** No es demo-ware. Caveats: WASM va ~7–15 % más lento que el binario nativo (161 ms vs 150 ms), solo se probó Chromium/Node (no Firefox/Safari/móvil), y el preview `file://` de OpenCode aplica una CSP sin `wasm-unsafe-eval` (Chrome real no; se verificó con Chrome stock).

**Impacto:** sin penalización adicional; mitiga el riesgo de empaquetado y refuerza el canal pull (un HTML que se abre con doble clic).

---

### A7 — «Tu foso es de 3.000 líneas que cualquiera copia en un trimestre»

**Ataque:** «IfcOpenShell ya tiene un núcleo C++ y una comunidad enorme; buildingSMART publica validadores; no tienes datos propietarios, efectos de red ni patentes. Si tu producto funciona, IfcOpenShell añade un CLI rápido o un validador WASM y te deja sin foso.»

**Evidencia:** el motor es real (3.081 líneas C++17 propias + 1.716 de tablas IFC generadas; parser STEP, evaluador IDS, ABI WASM, informe JSON/HTML), con 334/334 oficiales, 49 casos sucios, 35 OOS, fuzz y ASan/UBSan. Pero el conocimiento es público (IDS 1.0, esquemas IFC) y el incumbente es OSS con comunidad. El foso realista es **ejecución + conformidad + empaquetado local/WASM + corpus de regresión**, no una barrera estructural.

**Resultado:** **parcialmente confirmado.** La ventana existe (IfcOpenShell es Python y no tiene producto CI/WASM; buildingSMART no vende herramienta), pero es finita y replicable.

**Impacto:** foso −1 (18→17).

---

### A8 — «Benchmark y verificador auto-gestionados, una sola máquina, sin CI»

**Ataque:** «Todo lo firmas tú, en tu M2, con tus scripts. No hay CI Linux/Windows, no hay segundo evaluador, no hay benchmark con hardware distinto.»

**Evidencia:** Apple M2 arm64, macOS, clang 23.1.7, 5 repeticiones CLI / 3 in-process, `nice -n 15` y un solo hilo. `verify.py` es stdlib e independiente del motor, pero escrito por el mismo agente. El benchmark WASM se ejecutó en Node 25 y Chrome 159; no hay Firefox/Safari/móvil ni Linux/Windows. Se encontró y corrigió un falso positivo del verificador en concurrencia (`demo_30s.sh` + `verify.py` a la vez) y, con `tools/cli_smoke.py`, un footgun de `--strict-version` (cuando ninguna spec aplicaba al esquema, filtraba todas y devolvía PASS con 0 specs; ahora devuelve exit 2 sin informe; 8/8 checks CLI PASS).

**Resultado:** **confirmado como limitación.** La reproducibilidad local es sólida; la validez externa es limitada.

**Impacto:** shock −? ya contabilizado en A1; no se resta dos veces, pero se explicita en el veredicto.

---

### A9 — «Seguridad y cadena de suministro»

**Ataque:** «Un binario C++ que parsea ficheros no confiables y una página que ejecuta WASM: XXE, ReDoS, agotamiento de memoria, dependencias ocultas.»

**Evidencia:** ejecutable nativo sin dependencias de terceros (solo libc/libc++); WASM sin librerías JS de terceros; la página standalone no hace peticiones de red; 10/10 sondas de seguridad pasan (A5); ASan/UBSan 334+49 limpio; fuzz 22.100 entradas. Residual: regex sin timeout y parseo de IFC de tamaño arbitrario en memoria (un fichero malicioso de varios GB puede agotar RAM; no hay límite de tamaño configurable).

**Resultado:** **aguanta con residual documentado.** No hay hallazgo crítico.

**Impacto:** sin cambio de puntuación; se añade a limitaciones.

---

### A10 — «La distribución pull es una fantasía: no hay repo, ni Action, ni audiencia»

**Ataque:** «‘Pull-only’ no significa nada si nadie te encuentra. No hay URL pública, ni GitHub Action, ni landing, ni mensajes enviados, ni descargas. El canal 11/15 de Fase 2 era una hipótesis.»

**Evidencia:** el workspace es local; no hay publicación (prohibido por las reglas de la expedición). Existen activos utilizables: CLI, HTML standalone, demo de 7,35 s, README, benchmark reproducible, 35 ficheros OOS, suite oficial. El plan de 48 h a €0 está escrito pero **no ejecutado**.

**Resultado:** **confirmado.** El canal es plausible pero no validado.

**Impacto:** canal −1 (11→10).

---

### A11 — «El negocio gratis vs Pro es difuso y el Pro no existe»

**Ataque:** «Regalas el CLI completo; el Pro (SARIF, HTML de marca, plantillas CI, soporte) no está implementado ni tiene precio. El coste marginal de servidor es 0, pero el coste de soporte, portabilidad y ventas no.»

**Evidencia:** tabla free/Pro en README; no hay SARIF ni Action empaquetada; el precio es una hipótesis; no hay clientes. El coste marginal de distribución sí es ~0 €: binario 582 KB, WASM 753 KB, HTML 1,05 MB, sin servidor.

**Resultado:** **parcialmente confirmado.** La economía unitaria es excelente si hay demanda; la demanda y el empaquetado Pro son el hueco.

**Impacto:** economía 14/15 (se mantiene por el 0 € marginal real); canal ya penalizado en A10.

---

### A12 — «La puntuación es auto-asignada; la regla de pivote es ambigua»

**Ataque:** «Nadie externo te ha puntuado. Además tu criterio de pivote decía “speedup <10× en el caso realista → pivote”; en in-process realista tienes 6,55×. ¿Por qué no pivotas a C8?»

**Análisis honesto:** el criterio pre-declarado en `02_premortem_ranking.md` se fijó antes de tener la medición in-process; el caso realista CLI (el que experimenta un usuario/CI) da **10,80×**, y el caso de 38 specs in-process da **10,43×**, pero el caso realista de 4 specs in-process da **6,55×**. La puntuación final de la rúbrica es **86/100 ≥ 85**, por lo que la regla de pivote por puntuación no se activa. **Si se interpreta el criterio de velocidad como estrictamente in-process en el caso realista, la puntuación honesta sería 84/100 (NO_SHOCK) y el plan exigiría pivote a C8.** No se oculta: se recoge en la tabla de sensibilidad (§3.4). La lectura adoptada (86, CONDITIONAL) se basa en que (a) el usuario final y el CI usan CLI o navegador, donde el umbral ≥10× se cumple en los casos principales (10,80× CLI; 18,9× demo; 10,43× in-process 38 specs; 9,8× API WASM en memoria), y (b) el shock de correctitud es independiente y severo. Aun así, la ambigüedad es la razón principal por la que el veredicto es **CONDITIONAL y no TRUE_SHOCK**.

---

## 3.3 Re-puntuación rúbrica (pre-mortem → Red-Team)

| Dimensión | Máx. | Fase 2 | Red-Team | Δ | Justificación honesta |
|---|---:|---:|---:|---:|---|
| Dolor económico | 25 | 23 | **23** | 0 | Impuesto recurrente y creciente documentado (Solibri 2.109 €/año, 140 modelos/semanas de limpieza, 20 min por 20 MB en IfcTester); WTP sin validar. |
| Shock 30 s | 25 | 24 | **22** | −2 | 334/334 vs 312/334, holdout 18/18 vs 10/18, 35/35 OOS, CLI 10,8×–22,6×, navegador 181 ms; pero in-process realista 6,55× (<10×) y una sola máquina. |
| Foso técnico | 20 | 18 | **17** | −1 | Motor C++17 real + WASM + corpus + conformidad; sin datos propietarios, efectos de red ni barrera fuerte frente a IfcOpenShell. |
| Canal pull | 15 | 11 | **10** | −1 | Canales plausibles (GitHub, buildingSMART, CI, búsqueda «IfcTester slow»); nada publicado ni Action/audiencia todavía. |
| Economía unitaria | 15 | 14 | **14** | 0 | Servidor 0 €; un binario/HTML offline; Pro offline previsto; coste de soporte/portabilidad no nulo; precio sin validar. |
| **Total** | **100** | **90** | **86** | **−4** | **CONDITIONAL_85_89** (no TRUE_SHOCK: faltan 4 puntos y validación externa). |

---

## 3.4 Sensibilidad y regla de pivote

| Escenario | Dolor | Shock | Foso | Canal | Economía | Total | Veredicto |
|---|---:|---:|---:|---:|---:|---:|---|
| **Base Red-Team (adoptado)** | 23 | 22 | 17 | 10 | 14 | **86** | **CONDITIONAL_85_89** |
| Lectura estricta: exigir ≥10× in-process en el caso realista de 4 specs | 23 | 20 | 17 | 10 | 14 | **84** | NO_SHOCK → pivote C8 según plan |
| Optimista: 3 design partners validan WTP en 48 h | 24 | 23 | 17 | 13 | 15 | **92** | TRUE_SHOCK |
| Pesimista: nadie paga, IfcOpenShell publica CLI rápido | 20 | 22 | 13 | 7 | 10 | **72** | NO_SHOCK |

**Decisión:** se adopta la fila base (86 → **CONDITIONAL_85_89**); no se pivota porque la puntuación es ≥85. ELAPSED en el momento del veredicto ≈ 6,83 h (< 8 h hasta el corte de pivote, 28.800 s), pero el pivote no se activa por puntuación, no por falta de tiempo. Si un revisor adopta la lectura estricta (84), el pivote a C8 sería la acción coherente con el plan; el análisis de C8 está en `02_premortem_ranking.md` (75/100, reserva) y no se ha construido.

---

## 3.5 Qué haría falta para TRUE_SHOCK (≥90)

1. **Velocidad in-process ≥10× también en el caso realista de 4 specs**: optimizar el parseo STEP (objetivo <80 ms para 49 MB) o medir en 3 máquinas/sistemas (Linux x86_64, Apple Silicon, Windows) con CI reproducible.
2. **Auditoría externa de correctitud**: un tercero (p. ej. coordinador BIM o mantenedor de xBIM/Solibri) valida una muestra ciega de 50+ modelos/IDS reales; comparación con Solibri/xBIM, no solo IfcTester.
3. **Corpus ciego de terceros** y prueba de propiedades XSD exóticas (`totalDigits`, `fractionDigits`, `whiteSpace`) y clasificaciones IFC4X3 complejas; timeout explícito de regex y límite de tamaño de fichero.
4. **Validación de disposición a pagar**: 48 h con 20 mensajes, 3–5 llamadas, 2 cartas de intención o prepagos; implementar el Pro mínimo (SARIF + HTML de marca + Action CI) y probar precio.
5. **Empaquetado y canal**: release macOS/Linux/Windows, GitHub Action, página de aterrizaje, vídeo de 30 s, tutorial «IfcTester lento → IDS-Bolt»; medir descargas, tiempo hasta el primer check y conversión.
6. **Cerrar la ambigüedad del criterio de pivote** y, si se mantiene in-process como vara, mejorar el motor antes de reclamar TRUE_SHOCK.

---

## 3.6 Evidencia reproducible

```sh
# Verificación independiente (PASS, 2 pasadas, 34/34 mutaciones, 6/6 tampers, 0 huérfanos)
nice -n 15 python3 mvp_shock_01_ids_bolt/verify.py

# Demo de 30 segundos (7,35 s; Bolt 0,142 s vs IfcTester 2,681 s = 18,89×; suite 334/334; verify PASS)
nice -n 15 ./demo_30s.sh

# Benchmark hostil, OOS, WASM, sanitizers, fuzz, seguridad
nice -n 15 .venv/bin/python tools/bench_hostile.py
nice -n 15 .venv/bin/python tools/run_samples_oos.py
nice -n 15 python3 tools/wasm_conformance.py
nice -n 15 node tools/test_wasm_api.mjs
nice -n 15 python3 tools/sanitizer_run.py
nice -n 15 python3 tools/fuzz_idsbolt.py 600 20261221 benchmarks/fuzz_report.json
nice -n 15 python3 tools/security_probe.py
nice -n 15 python3 tools/cli_smoke.py

# Navegador real file:// (Chrome stock + CDP; ver cabecera de tools/cdp_web_file_test.mjs)
node tools/cdp_web_file_test.mjs
```

**Artefactos clave:** `benchmarks/report.md`, `benchmarks/results.csv`, `benchmarks/idsbolt_official_suite.json`, `benchmarks/ifctester_official_suite.json`, `benchmarks/samples_oos.json`, `benchmarks/wasm_conformance.json`, `benchmarks/sanitizer_report.json`, `benchmarks/security_report.json`, `benchmarks/web_ui_file_chrome.json`, `benchmarks/logs/web_ui_file_chrome.png`, `benchmarks/logs/demo_30s_rerun.log`, `mvp_shock_01_ids_bolt/verify_logs/verify_report.{txt,json}`, `mvp_shock_01_ids_bolt/README.md`.

---

## 3.7 Veredicto

> **86/100 — CONDITIONAL_85_89.** IDS-Bolt es un producto técnicamente real y reproducible: motor C++17 propio, 334/334 oficiales frente a 312/334 de IfcTester, 35/35 ficheros reales externos sin discrepancias, 10,8×–22,6× en CLI, 181 ms en pestaña para un IFC de 49 MB, WASM offline verificado en Chrome stock y verificador independiente PASS. No llega a **TRUE_SHOCK (≥90)** porque el 10× no es universal in-process (6,55× en el IDS realista de 4 specs), el foso es replicable por el incumbente OSS, el canal pull no se ha activado y la disposición a pagar no está validada. El riesgo decisivo ya no es técnico sino comercial: **¿pagaría un coordinador BIM por un CLI cuando IfcTester es gratis?** El test de 48 h a €0 de `FINAL_SHOCK_REPORT.md` está diseñado para responderlo.
