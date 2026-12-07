# proTem100

Firmware para processamento digital de subgraves na placa **STM32F407G-DISC1**, implementando um **filtro passa-baixas Butterworth de 2ª ordem em 100 Hz** (taxa nominal de **48 kHz**, áudio PCM de 16 bits) com alternância em tempo real entre sinal original (*bypass*) e sinal filtrado na saída de fone do codec **CS43L22**.

Repositório auxiliar (geração de sinais, extração de RAM via GDB e gráficos/Bode):
https://github.com/alcalcides/proTem100Aux

---

## O que o firmware faz

1. Inicializa o clock do sistema a **168 MHz**, o **I2S3** a **48 kHz** (`47 991,07 Hz` reais) e configura o codec **CS43L22** por **I2C1**.
2. Seleciona na memória Flash uma das 15 faixas senoidais da `playList[]` (`PLAYLIST_INDEX`, índices `0..14`), incluindo subgraves (`40 Hz` a `80 Hz`), banda de corte (`100 Hz`, estéreo e mono), banda de atenuação (`150 Hz` a `12000 Hz`, estéreo e mono).
3. Copia o sinal para `audioBuffer` na SRAM (modo *bypass*) ou aplica o filtro Butterworth de 2ª ordem em `100 Hz` com aquecimento prévio (*warm-up* de regime permanente); faixas mono são expandidas para quadros intercalados L/R no barramento I²S.
4. Transmite o buffer continuamente em **DMA1 Stream 5 circular** para o DAC.
5. Monitora o botão azul `B1` (`PA0`) com *debounce* de `50 ms` por estabilidade de estado para alternar entre *bypass* e filtro em tempo de execução executando a sequência segura do CS43L22 (Seção 4.10) antes de parar o DMA/I²S, atualizando o LED vermelho (`LD5`).

---

## Hardware e pinagem

| Componente / Periférico | Especificação / Pinos | Função |
|---|---|---|
| **Placa / MCU** | STM32F407G-DISC1 (`STM32F407VGT6`) | Cortex-M4F @ 168 MHz (`fpv4-sp-d16`), 1 MB Flash, 128 KB SRAM |
| **Codec de áudio** | Cirrus Logic **CS43L22** | DAC estéreo + amplificador de fone P2 (endereço HAL `0x94`) |
| **Controle I²C** | `I2C1` (`PB6` SCL, `PB9` SDA, `PD4` Reset) | Configuração do codec @ 100 kHz, PCM `0 dB` (`0x00`), Master `-19 dB` (`0xDA`) |
| **Áudio I²S + DMA** | `I2S3` (`PA4` WS, `PC7` MCK, `PC10` SCK, `PC12` SD; pinos em `GPIO_SPEED_FREQ_HIGH`) + `DMA1 Stream 5` | Mestre Philips 16 bits, `MCLK = 256 Fs`, loop circular da SRAM |
| **Botão `B1`** | `PA0` | Borda de subida alterna *bypass* ↔ filtro Butterworth 100 Hz |
| **LEDs** | `LD6` azul (`PD15`), `LD5` vermelho (`PD14`), `LD3` laranja (`PD13`) | `LD6` batimento `TIM7` (0,5 s); `LD5` filtro ativo; `LD3` erro fatal (`ERROR_CODE`) |

Códigos de erro gravados em `ERROR_CODE` (`userErrorHandler`): `1` índice inválido na playlist, `2` falha no CS43L22, `3` tamanho de buffer inválido, `4` erro ao parar DMA I²S, `5` erro ao iniciar DMA I²S.

---

## Equações principais

### 1. Relógio I²S (`48 kHz`)

Com cristal `HSE = 8 MHz`, `PLLM = 8`, `PLLI2SN = 258`, `PLLI2SR = 3` e `MCKOE = 1` (`I2SDIV = 3`, `ODD = 1`):

$$\text{I2SCLK} = \frac{f_{\text{HSE}}}{\text{PLLM}} \cdot \frac{\text{PLLI2SN}}{\text{PLLI2SR}} = 1\text{ MHz} \cdot \frac{258}{3} = 86\text{ MHz}$$

$$F_s = \frac{\text{I2SCLK}}{256 \cdot (2 \cdot \text{I2SDIV} + \text{ODD})} = \frac{86\text{ MHz}}{256 \cdot (2 \cdot 3 + 1)} = 47\,991{,}07\text{ Hz} \quad (\text{erro } -0{,}019\%)$$

### 2. Filtro Butterworth de 2ª ordem ($f_c = 100\text{ Hz}$, $f_s = 48\text{ kHz}$)

Projetado via transformada bilinear com pré-distorção ($K = \tan(\pi f_c / f_s) \approx 0{,}00654508$, $Q = 1/\sqrt{2}$):

$$H(z) = \frac{b_0 + b_1 z^{-1} + b_2 z^{-2}}{1 + a_1 z^{-1} + a_2 z^{-2}}, \qquad |H(f)| \approx \frac{1}{\sqrt{1 + (f / f_c)^4}}$$

$$\text{norm} = \frac{1}{1 + \frac{K}{Q} + K^2}, \quad b_0 = b_2 = K^2\,\text{norm}, \quad b_1 = 2b_0, \quad a_1 = 2(K^2 - 1)\,\text{norm}, \quad a_2 = \left(1 - \frac{K}{Q} + K^2\right)\text{norm}$$

Equações em **Forma Direta II Transposta** (`float32` na FPU):

$$y[n] = b_0 x[n] + z_1[n-1], \qquad z_1[n] = b_1 x[n] - a_1 y[n] + z_2[n-1], \qquad z_2[n] = b_2 x[n] - a_2 y[n]$$

Para evitar descontinuidade na emenda circular do DMA, o filtro executa ciclos inteiros de aquecimento por pelo menos $2400$ quadros ($50\text{ ms}$) antes de gravar o ciclo final em `audioBuffer`, seguido de arredondamento e saturação em $[-32768, 32767]$.

### 3. Sinais de teste ($1$ ciclo fechado)

$$x[n] = \text{round}\left(32767 \cdot \sin\left(\frac{2\pi n}{N}\right)\right), \qquad N = \frac{f_s}{f} \in \mathbb{Z}$$

---

## Como importar e rodar na STM32CubeIDE e na placa

1. Na **STM32CubeIDE**, acesse **File → Import… → General → Existing Projects into Workspace** e selecione apenas a subpasta `STM32CubeIDE/` deste repositório.
2. Em `Core/Src/main.c`, escolha a faixa desejada em `PLAYLIST_INDEX` (`0..14`) e o estado inicial do filtro em `INITIAL_FILTER_STATE` (`0U` *bypass*, `1U` ativo).
3. Conecte a **STM32F407G-DISC1** via USB ST-LINK e um fone na saída P2 verde.
4. Execute **Project → Clean…**, depois **Build Project** e **Run** (ou **Debug**).
5. Confira `LD6` piscando a cada `0,5 s`, ouça o tom no fone e pressione o botão azul `B1` para alternar entre o sinal original (`LD5` apagado) e o sinal filtrado em `100 Hz` (`LD5` aceso).

### Testes automatizados no host

```bash
make -C tests all && make -C tests clean
```
