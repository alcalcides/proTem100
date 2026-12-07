# proTem100

Firmware para processamento digital de áudio em tempo real na placa **STM32F407G-DISC1** (taxa nominal de **48 kHz**, PCM 16 bits estéreo), com **filtros digitais selecionáveis por constante** (`FILTER_INDEX`: passa-baixas **100 Hz**, passa-altas **1000 Hz** e passa-faixa **300–3400 Hz**) e suporte tanto a tons senoidais de calibração quanto a uma **faixa musical chiptune 8-bit em tempo real** com alternância imediata entre *bypass* e filtro na saída P2 do codec **CS43L22**.

Repositório auxiliar (geração de sinais, extração de RAM via GDB e gráficos/Bode):
https://github.com/alcalcides/proTem100Aux

---

## O que o firmware faz

1. Inicializa o clock do sistema a **168 MHz**, o **I2S3** a **48 kHz** (`47 991,07 Hz` reais) e configura o codec **CS43L22** por **I2C1**.
2. Seleciona na tabela `playList[]` (`PLAYLIST_INDEX`, índices `0..15`):
   - **Índices `0..14` (`AUDIO_TRACK_PCM_LOOP`)**: faixas senoidais de 1 ciclo em Flash (`40 Hz` a `12000 Hz`, estéreo e mono), copiadas ou filtradas para `audioBuffer` em modo circular DMA estático (compatível com extração via GDB).
   - **Índice `15` (`Chiptune8Bit`, `AUDIO_TRACK_SYNTH_CHIPTUNE`)**: sintetizador retro de 4 vozes em tempo real executando *Rondo Alla Turca* (Mozart, K. 331 — domínio público), combinando linha de baixo `< 100 Hz`, melodia/arpejo em `207–1319 Hz` e percussão por LFSR.
3. Seleciona em `FILTER_INDEX` (`0..2`) o filtro aplicado quando ativo:
   - `0` (`AUDIO_FILTER_LPF_100HZ`): passa-baixas Butterworth 2ª ordem em `100 Hz` (isolamento de subgrave).
   - `1` (`AUDIO_FILTER_HPF_1000HZ`): passa-altas Butterworth 2ª ordem em `1000 Hz` (corte de graves e médios baixos).
   - `2` (`AUDIO_FILTER_BPF_300_3400HZ`): passa-faixa Butterworth 4ª ordem em `300–3400 Hz` (cascata SOS, banda telefônica/voz).
4. Na faixa `Chiptune8Bit`, opera em **streaming DMA ping-pong** sobre metades de `1200` meias-palavras (`600` quadros = `12,5 ms` por metade dentro de `audioBuffer[2400]`), mantendo o estado dos *biquads* continuamente aquecido e aplicando *crossfade* linear de `5,33 ms` (`256` quadros) ao alternar *bypass* ↔ filtro sem interromper o DMA.
5. Monitora o botão azul `B1` (`PA0`) com *debounce* de `50 ms` por estabilidade de estado e atualiza o LED vermelho (`LD5`) de acordo com `isFilterEnabled`. Nas faixas estáticas (`0..14`), executa a sequência segura de *power-down* do CS43L22 (Seção 4.10) antes de reescrever o buffer; na faixa *streaming* (`15`), a comutação ocorre ao vivo no próximo bloco.

---

## Hardware e pinagem

| Componente / Periférico | Especificação / Pinos | Função |
|---|---|---|
| **Placa / MCU** | STM32F407G-DISC1 (`STM32F407VGT6`) | Cortex-M4F @ 168 MHz (`fpv4-sp-d16`), 1 MB Flash, 128 KB SRAM |
| **Codec de áudio** | Cirrus Logic **CS43L22** | DAC estéreo + amplificador de fone P2 (endereço HAL `0x94`) |
| **Controle I²C** | `I2C1` (`PB6` SCL, `PB9` SDA, `PD4` Reset) | Configuração do codec @ 100 kHz, PCM `0 dB` (`0x00`), Master `-19 dB` (`0xDA`) |
| **Áudio I²S + DMA** | `I2S3` (`PA4` WS, `PC7` MCK, `PC10` SCK, `PC12` SD; pinos em `GPIO_SPEED_FREQ_HIGH`) + `DMA1 Stream 5` | Mestre Philips 16 bits, `MCLK = 256 Fs`, loop circular ou *ping-pong* da SRAM |
| **Botão `B1`** | `PA0` | Borda de subida alterna *bypass* ↔ filtro selecionado em `FILTER_INDEX` |
| **LEDs** | `LD6` azul (`PD15`), `LD5` vermelho (`PD14`), `LD3` laranja (`PD13`) | `LD6` batimento `TIM7` (0,5 s); `LD5` filtro ativo; `LD3` erro fatal (`ERROR_CODE`) |

Códigos de erro gravados em `ERROR_CODE` (`userErrorHandler`): `1` índice inválido na playlist, `2` falha no CS43L22, `3` tamanho de buffer inválido, `4` erro ao parar DMA I²S, `5` erro ao iniciar DMA I²S, `6` índice de filtro fora da tabela `filterList[]`.

---

## Equações principais

### 1. Relógio I²S (`48 kHz`)

Com cristal `HSE = 8 MHz`, `PLLM = 8`, `PLLI2SN = 258`, `PLLI2SR = 3` e `MCKOE = 1` (`I2SDIV = 3`, `ODD = 1`):

$$\text{I2SCLK} = \frac{f_{\text{HSE}}}{\text{PLLM}} \cdot \frac{\text{PLLI2SN}}{\text{PLLI2SR}} = 1\text{ MHz} \cdot \frac{258}{3} = 86\text{ MHz}$$

$$F_s = \frac{\text{I2SCLK}}{256 \cdot (2 \cdot \text{I2SDIV} + \text{ODD})} = \frac{86\text{ MHz}}{256 \cdot (2 \cdot 3 + 1)} = 47\,991{,}07\text{ Hz} \quad (\text{erro } -0{,}019\%)$$

### 2. Filtros IIR Butterworth (`fs = 48 kHz`)

Todas as seções usam transformada bilinear com pré-distorção ($K = \tan(\pi f_c / f_s)$, $Q = 1/\sqrt{2}$, $\text{norm} = (1 + K/Q + K^2)^{-1}$) em **Forma Direta II Transposta** (`float32` na FPU):

$$y[n] = b_0 x[n] + z_1[n-1], \qquad z_1[n] = b_1 x[n] - a_1 y[n] + z_2[n-1], \qquad z_2[n] = b_2 x[n] - a_2 y[n]$$

- **Passa-baixas 2ª ordem (`FILTER_INDEX = 0`, $f_c = 100\text{ Hz}$):** $b_0 = b_2 = K^2\,\text{norm}$, $b_1 = 2b_0$ ($-3{,}01\text{ dB}$ em $100\text{ Hz}$, $-12{,}3\text{ dB}$ em $200\text{ Hz}$, $-24{,}1\text{ dB}$ em $400\text{ Hz}$).
- **Passa-altas 2ª ordem (`FILTER_INDEX = 1`, $f_c = 1000\text{ Hz}$):** $b_0 = b_2 = \text{norm}$, $b_1 = -2\,\text{norm}$ ($-40{,}0\text{ dB}$ em $100\text{ Hz}$, $-3{,}01\text{ dB}$ em $1000\text{ Hz}$, $0{,}00\text{ dB}$ acima de $6\text{ kHz}$).
- **Passa-faixa 4ª ordem (`FILTER_INDEX = 2`, $300\text{–}3400\text{ Hz}$):** cascata SOS de HPF 2ª ordem ($300\text{ Hz}$) seguido de LPF 2ª ordem ($3400\text{ Hz}$) para evitar perda de precisão dos polos em `float32` ($\le -19{,}1\text{ dB}$ em $100\text{ Hz}$, $-3{,}01\text{ dB}$ em $300\text{ Hz}$ e $3400\text{ Hz}$, $-25{,}8\text{ dB}$ em $12\text{ kHz}$).

Nos tons periódicos estáticos (`0..14`), cada filtro executa ciclos de aquecimento prévios (`settleFrames`: `2400`, `960` e `1920` quadros) antes de gravar `audioBuffer`. No modo *streaming* (`15`), o filtro avança continuamente mesmo em *bypass* com mistura linear `wetMix` variando por $\pm 1/256$ por amostra ($5{,}33\text{ ms}$).

### 3. Sinais de teste e sintetizador chiptune 8-bit

- **Tons `0..14`:** 1 ciclo fechado $x[n] = \text{round}\!\left(32767 \sin(2\pi n / N)\right)$ com $N = f_s / f \in \mathbb{Z}$.
- **Faixa `15` (`Chiptune8Bit`):** partitura de `128` semicolcheias a `120 BPM` (`6000` quadros = `125 ms` por passo, ciclo de `16,0 s`) com 4 vozes NCO (`uint32_t`, incremento $\lfloor f \cdot 2^{32}/f_s + 0{,}5\rfloor$): baixo triangular em $51{,}9\text{–}98{,}0\text{ Hz}$, melodia pulso $25\%$ sem nível DC em $415\text{–}1319\text{ Hz}$, arpejo quadrado em $207\text{–}523\text{ Hz}$ e percussão por LFSR Galois de 15 bits ($x^{15} + x^{14} + 1$).

---

## Como importar e rodar na STM32CubeIDE e na placa

1. Na **STM32CubeIDE**, acesse **File → Import… → General → Existing Projects into Workspace** e selecione apenas a subpasta `STM32CubeIDE/` deste repositório.
2. Em `Core/Src/main.c`, configure:
   - `PLAYLIST_INDEX`: `0..14` para os tons senoidais ou **`15`** para a música 8-bit (`Chiptune8Bit`).
   - `FILTER_INDEX`: **`0`** (`AUDIO_FILTER_LPF_100HZ`), **`1`** (`AUDIO_FILTER_HPF_1000HZ`) ou **`2`** (`AUDIO_FILTER_BPF_300_3400HZ`).
   - `INITIAL_FILTER_STATE`: `0U` para iniciar em *bypass* ou `1U` com filtro ativo.
3. Conecte a **STM32F407G-DISC1** via USB ST-LINK e um fone na saída P2 verde.
4. Execute **Project → Clean…**, depois **Build Project** e **Run** (ou **Debug**).
5. Confira `LD6` piscando a cada `0,5 s`, ouça o sinal/música no fone e pressione o botão azul `B1` para alternar ao vivo entre *bypass* (`LD5` apagado) e o filtro selecionado em `FILTER_INDEX` (`LD5` aceso).

### Testes automatizados no host

```bash
make -C tests all && make -C tests clean
```
