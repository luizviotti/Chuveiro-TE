# CLAUDE.md

Guia para o Claude Code (e para pessoas) trabalharem neste repositório.

## Visão geral

Firmware de um **chuveiro termoeletrônico** para **ESP32** (Arduino framework, PlatformIO). O sistema mistura água quente e fria via servo-válvulas e, quando a fonte quente não é suficiente, aciona uma resistência por **burst firing** num SSR, buscando a temperatura escolhida pelo usuário.

- Linguagem: C++ (Arduino-ESP32 core **2.0.x** — a API de timer usada, `timerBegin(n, prescaler, up)` / `timerAlarmWrite`, **não existe no core 3.x**).
- Código, comentários, nomes e commits em **português**.
- Diagrama UML: `Uml ChuveiroTE.pdf`.
- **Hardware de potência (230/127 V + água)**: toda mudança precisa preservar as garantias de segurança descritas abaixo.
- Proteções de hardware no projeto oficial: fusível acoplado à fonte de energia e chave geral de segurança. O software é a camada de controle, não a única proteção.
- Status: protótipo de bancada em construção; nenhuma constante empírica foi calibrada ainda.

## Comandos

```bash
pio run                      # compila (env esp32dev)
pio run -t upload            # grava no ESP32
pio device monitor -b 115200 # monitor serial (o código atual não usa Serial)
pio check                    # análise estática (cppcheck)
pio test                     # testes em test/ (pasta ainda vazia)
```

Testes de bancada (ver seção própria abaixo):

```bash
pio run -e teste_motores -t upload # pot. GPIO 34 gira os 3 servos; temperaturas e vazão no display
pio run -e teste_vazao -t upload   # diagnóstico do YF-B6: nível do pino, pulsos/s, L/min
pio run -e teste_pid -t upload     # sintonia do PID de mistura em tempo real pelo serial
```

Dependências são resolvidas automaticamente por `lib_deps` em `platformio.ini`.

## Estrutura

| Arquivo | Classe | Papel |
|---|---|---|
| `include/config.h`, `src/config.cpp` | `namespace Config` | Pinagem, ganhos PID, tolerâncias, limites, `portMUX_TYPE` das ISRs. **Único lugar para constantes empíricas.** |
| `include/shower_control.h`, `src/shower_control.cpp` | `Controller` | Orquestrador: dono de todas as outras classes e das variáveis de processo. |
| `include/pid_control.h`, `src/pid_control.cpp` | `ControlePID` | Dois PIDs (`br3ttb/PID`): mistura (válvulas) e aquecimento (resistência). |
| `include/ssr_control.h`, `src/ssr_control.cpp` | `ControleSsr` | Burst firing via timer de hardware 0 (ISR). |
| `include/temperature_read.h`, `src/temperature_read.cpp` | `LeitorTemperatura` | 3× DS18B20 (frio, quente, misto) num barramento OneWire, leitura assíncrona de 11 bits (~400 ms). Endereços **hardcoded** no header. |
| `include/flow_sensor.h`, `src/flow_sensor.cpp` | `LeitorVazao` | YF-B6 via `attachInterrupt`; `f(Hz) = 6.6 × Q(L/min)`. |
| `include/valve_control.h`, `src/valve_control.cpp` | `ControleValvula` | Três servos (`ESP32Servo`): válvula quente, válvula fria (inversa à quente, mesmo `output_mix`) e válvula de vazão. |
| `src/main.cpp` | — | `Controller chuveiro;` global; `setup()` → `begin()`, `loop()` → `run()`. |
| `src/testes/*.cpp` | — | Programas de bancada, cada um com seu `env` no `platformio.ini`. O `env:esp32dev` os exclui (`build_src_filter = +<*> -<testes/>`). |

## Fluxo de dados

Todas as variáveis de processo (`double`) vivem no `Controller` e são passadas **por referência** às classes filhas no construtor. Ordem de declaração dos membros importa: as variáveis precisam vir antes dos objetos que guardam referências a elas.

| Variável (`Controller`) | Escrita por | Lida por |
|---|---|---|
| `input_temp` (escolha do usuário, 20–45 °C) | potenciômetro em `run()` | `atualizarSetpoint()` |
| `setpoint` (alvo efetivo) | `atualizarSetpoint()`: `max(input_temp, temp_fria)` | PIDs (setpoint), `definirModoOperacao`, display |
| `input_vazao` (0–100 %) | potenciômetro em `run()` | `ControleValvula` (válvula de vazão) |
| `temp_mista` | `LeitorTemperatura` | PIDs (**input/feedback**) |
| `temp_quente` | `LeitorTemperatura` | `definirModoOperacao` |
| `temp_fria` | `LeitorTemperatura` | `atualizarSetpoint` |
| `output_mix` (0–100 %) | PID de mistura / `abrirValvulaQuente()` | `ControleValvula` (válvula quente = X %, fria = 100 − X %) |
| `output_heat` (0–100 %) | PID de aquecimento | `ssr.setNumeroCiclos()` |

Pipeline de `Controller::run()`:

```
ler sensores (sempre) → tratar transição on/off → [se ligado] ler potenciômetros
→ atualizarSetpoint → definirModoOperacao → pid.computar → ssr.setNumeroCiclos (HEAT) → válvulas → display
```

## Máquina de estados

**Liga/desliga**: botão em `PIN_ON_OFF` (ISR `chave()` com debounce de `Config::DEBOUNCE_MS`) alterna `estado_atual`. `run()` compara com `ultimo_estado` e chama `liga()` ou `desliga()` **uma vez** por transição. O sistema inicia desligado (`begin()` chama `desliga()`).

**Modo de operação** (`definirModoOperacao`), com histerese `±MODULO_TOLERANCIA`:
- `MIX_ONLY`: SSR desligado, PID de mistura em AUTOMATIC controla as válvulas quente e fria (inversamente proporcionais).
- `HEAT_ASSIST`: válvula quente 100 %, PID de aquecimento em AUTOMATIC controla o SSR.
- Os efeitos colaterais da transição (SetMode, `ssr.enable()/disable()`) ocorrem **somente quando o modo muda**. Chamar `ssr.enable()` ou `SetMode(MANUAL→AUTOMATIC)` a cada loop reinicia o burst firing e zera o integral do PID.

## Invariantes de segurança (não quebrar)

1. Resistência só liga com `leitor_vazao.vazaoSegura()` **e** `leitor_temp.leituraValida()`; senão força `MIX_ONLY` (SSR desligado).
2. `desliga()` sempre: `ssr.disable()`, PIDs em MANUAL, outputs zerados, válvulas fechadas.
3. Leituras `DEVICE_DISCONNECTED_C` (-127 °C) nunca alimentam o PID.
4. `ControleSsr::setNumeroCiclos` satura em 0–100 %; potência 0 deve de fato chegar à ISR.
5. O setpoint do PID nunca fica abaixo de `temp_fria` (alvo inatingível por mistura: o output ficaria preso em 0 com o integral acumulando).

## Convenções para ISRs (ESP32)

- Funções chamadas em interrupção são `IRAM_ATTR`, inclusive tudo que elas chamam.
- Não usar `float`/`double` dentro de ISR (FPU em ISR é problemático no ESP32): converter no loop e passar um `int` para a ISR (ver `ControleSsr::setNumeroCiclos`).
- Variáveis compartilhadas: `volatile` + `portENTER_CRITICAL(_ISR)` com os mutex de `Config` (`ssrMux`, `flowMux`).
- ISRs de métodos de instância usam o padrão `static instancia` + wrapper estático (`contadorPulsosWrapper`, `timerDisparoWrapper`, `wrapperChave`). Só existe uma instância de cada classe.

## Estilo

- Classes em PascalCase português (`LeitorVazao`, `ControleSsr`), métodos em camelCase (`atualizarLeitura`), membros em snake_case (alguns com `_` prefixado em `ControleSsr`/`ControleValvula`).
- Doxygen `/** @brief ... */` nos headers, `///<` para membros.
- Cada componente tem `begin()` chamado em `Controller::begin()`; não fazer acesso a hardware em construtores (objetos são globais/estáticos).
- Include guards `#ifndef X_H`.

## Testes de bancada (`src/testes/`)

Cada teste é um `setup()/loop()` próprio, compilado num `env` separado que inclui só os `.cpp` necessários via `build_src_filter`. Nenhum deles compila o `ControleSsr`: **a resistência nunca é acionada nos testes**.

| Env | Arquivo | O que faz |
|---|---|---|
| `teste_motores` | `teste_motores.cpp` | Pot. no GPIO 34 move os 3 servos juntos, mesmo sentido (sem a inversão Q/F). Display: `F..Q..M..` (temperaturas, `--.-` = sensor desconectado) e `V..L/m A..` (vazão, ângulo). Usa `brutaFria/Quente/Mista()` e `getVazao()`. |
| `teste_vazao` | `teste_vazao.cpp` | GPIO 32 em `INPUT` (sem pull-up, por causa do divisor de tensão). Serial e display: nível do pino, pulsos por interrupção, mudanças por polling, Hz, L/min. |
| `teste_pid` | `teste_pid.cpp` | PID de mistura com ganhos ajustáveis pelo serial; log CSV. `PIN_SSR` forçado em LOW. |

### `teste_pid`: comandos (115200 baud, um por linha)

| Comando | Efeito |
|---|---|
| `k <kp> <ki> <kd>` | `SetTunings` na hora (a br3ttb/PID não dá tranco: o integral é mantido) |
| `s <temp>` | setpoint (10–50 °C); avisa se inatingível (abaixo da fria / acima da quente) |
| `m <0-100>` | MANUAL com a válvula quente em X % (fria em 100 − X %) — teste de degrau |
| `a` | AUTOMATIC a partir da abertura atual (bloqueado sem leitura válida) |
| `v <0-100>` | válvula de vazão (começa **fechada**: abrir antes de testar) |
| `t <ms>` / `l <ms>` | sample time do PID / intervalo do log |
| `?` | ajuda, estado e cabeçalho CSV |

Saída: CSV `t_ms,modo,setpoint,temp_mista,temp_quente,temp_fria,output,vazao,kp,ki,kd,valida`; linhas de mensagem começam com `#`. Falha de DS18B20 em AUTO força MANUAL mantendo a abertura.

### Procedimento de sintonia (PID de mistura)

1. Água quente e fria ligadas, temperaturas de entrada estáveis; `v 100`.
2. Degrau em malha aberta: `m 30`, esperar estabilizar, `m 70`, registrar até estabilizar.
3. Da curva: **K** = ΔT / Δoutput (°C/%), **θ** = tempo morto, **τ** = tempo até 63 % da variação.
4. SIMC (PI): `Kp = τ / (K·2θ)`, `Ti = min(τ, 8θ)`, `Ki = Kp/Ti`, `Kd = 0`. Ganhos em unidades por segundo.
5. Malha fechada: `k ...`, `a`, degraus de setpoint (`s 30` → `s 35`). Oscila → ↓Kp; lento/erro em regime → ↑Ki. Kd só se necessário (leitura a cada ~400 ms amplifica ruído).
6. Copiar os ganhos finais para `KP_MIX/KI_MIX/KD_MIX` em `config.h`.

A mistura é não linear (o ganho K varia com a abertura e com as temperaturas de entrada): repetir o degrau em outras faixas e usar os ganhos da faixa mais sensível. Calibrar `ABERTURA_MAXIMA_VALVULA` antes, senão parte da faixa de saída fica morta.

**PID de aquecimento não pode ser sintonizado enquanto o sensor de vazão não funcionar**: sem `vazaoSegura()` o sistema fica em `MIX_ONLY` (invariante 1). Não contornar.

## Pendências conhecidas

- Sample time dos dois PID em `Config::SAMPLE_TIME_MIX_MS/HEAT_MS` (1000 ms): limitado pela leitura de ~400 ms dos DS18B20 e pelo atraso térmico da cápsula. Antes era 20 ms (mix) e 100 ms (heat), o que acumulava integral sobre leitura repetida.
- **Sensor de vazão YF-B6 sem leitura**: com a turbina parada o GPIO 32 fica em ~1,6 V (zona indefinida do ESP32: baixo < ~0,8 V, alto > ~2,5 V), alimentação de 5 V confirmada. Hipótese principal: o divisor de tensão (5 V → 3,3 V) carrega o pull-up interno do sensor e o nível alto cai. Diagnóstico não concluído; próximo passo é medir o fio amarelo solto do divisor. Alternativas: divisor de resistência maior (ex.: 33 k/68 k) ou diodo Schottky (cátodo no sensor, ânodo no GPIO, com pull-up ao 3,3 V). Enquanto isso, `vazaoSegura()` é sempre falso e a resistência nunca liga.
- Ganhos PID (`KP/KI/KD_*` = 1), `ABERTURA_MAXIMA_VALVULA`, `VAZAO_MINIMA_NECESSARIA` (15 L/min, alto para chuveiro) são placeholders até o protótipo de bancada ficar pronto para calibração.
- Endereços dos DS18B20 hardcoded em `temperature_read.h`; ao trocar um sensor, atualizar ali.
- Burst firing não é sincronizado com a passagem por zero da rede (depende de SSR com zero-cross).
- `test/` vazio; não há testes unitários.
