#include "audioFilters.h"
#include <stddef.h>

#define BUTTERWORTH_B0 4.24433681e-5f
#define BUTTERWORTH_B1 8.48867363e-5f
#define BUTTERWORTH_B2 4.24433681e-5f
#define BUTTERWORTH_A1 (-1.98148851f)
#define BUTTERWORTH_A2 0.98165828f
#define FILTER_SETTLE_FRAMES 2400U

typedef struct {
	float z1;
	float z2;
} BiquadState;

/**
 * @brief Processa uma amostra pela secao biquad Butterworth de 2a ordem (fc = 100 Hz, fs = 48 kHz) em Forma Direta II Transposta.
 * @param state Ponteiro para o estado interno (atrasos z1 e z2) do canal em processamento.
 * @param x Amostra de entrada em ponto flutuante.
 * @retval Amostra filtrada em ponto flutuante.
 */
static float processBiquadSample(BiquadState *state, float x) {
	float y = BUTTERWORTH_B0 * x + state->z1;
	state->z1 = BUTTERWORTH_B1 * x - BUTTERWORTH_A1 * y + state->z2;
	state->z2 = BUTTERWORTH_B2 * x - BUTTERWORTH_A2 * y;
	return y;
}

/**
 * @brief Arredonda e satura uma amostra em ponto flutuante para PCM assinado de 16 bits.
 * @param sample Valor da amostra em ponto flutuante.
 * @retval Amostra convertida para uint16_t (complemento de dois no intervalo [-32768, 32767]).
 */
static uint16_t floatToSignedPcm16(float sample) {
	if (!(sample == sample)) {
		return 0U;
	}
	float rounded = (sample >= 0.0f) ? (sample + 0.5f) : (sample - 0.5f);
	if (rounded > 32767.0f) {
		return (uint16_t)(int16_t)32767;
	}
	if (rounded < -32768.0f) {
		return (uint16_t)(int16_t)-32768;
	}
	return (uint16_t)(int16_t)rounded;
}

/**
 * @brief Aplica o filtro passa-baixas Butterworth de 2a ordem (100 Hz @ 48 kHz) sobre um ciclo estereo L/R intercalado.
 * @param inStereo Ponteiro para o vetor de entrada estereo na Flash.
 * @param outStereo Ponteiro para o buffer de saida estereo na SRAM.
 * @param lengthHalfwords Quantidade total de meias-palavras (uint16_t) do ciclo estereo.
 * @retval None
 */
void applyFilterButterworthLowPass100HzStereo(const uint16_t *inStereo, uint16_t *outStereo, uint16_t lengthHalfwords) {
	BiquadState stateL = {0.0f, 0.0f};
	BiquadState stateR = {0.0f, 0.0f};
	uint32_t frames;
	uint32_t usableHalfwords;
	uint32_t warmupCycles;

	if ((inStereo == NULL) || (outStereo == NULL) || (lengthHalfwords < 2U)) {
		return;
	}

	frames = (uint32_t)lengthHalfwords / 2U;
	usableHalfwords = frames * 2U;
	warmupCycles = ((uint32_t)FILTER_SETTLE_FRAMES + frames - 1U) / frames;

	for (uint32_t cycle = 0U; cycle < warmupCycles; cycle++) {
		for (uint32_t i = 0U; i < usableHalfwords; i += 2U) {
			float xL = (float)(int16_t)inStereo[i];
			float xR = (float)(int16_t)inStereo[i + 1U];
			(void)processBiquadSample(&stateL, xL);
			(void)processBiquadSample(&stateR, xR);
		}
	}

	for (uint32_t i = 0U; i < usableHalfwords; i += 2U) {
		float xL = (float)(int16_t)inStereo[i];
		float xR = (float)(int16_t)inStereo[i + 1U];
		float yL = processBiquadSample(&stateL, xL);
		float yR = processBiquadSample(&stateR, xR);
		outStereo[i] = floatToSignedPcm16(yL);
		outStereo[i + 1U] = floatToSignedPcm16(yR);
	}
}

/**
 * @brief Aplica o filtro passa-baixas Butterworth de 2a ordem (100 Hz @ 48 kHz) sobre um ciclo mono com aquecimento previo.
 * @param inMono Ponteiro para o vetor de entrada mono na Flash.
 * @param outMono Ponteiro para o buffer de saida mono na SRAM.
 * @param length Quantidade de amostras do ciclo mono.
 * @retval None
 */
void applyFilterButterworthLowPass100HzMono(const uint16_t *inMono, uint16_t *outMono, uint16_t length) {
	BiquadState state = {0.0f, 0.0f};
	uint32_t warmupCycles;

	if ((inMono == NULL) || (outMono == NULL) || (length == 0U)) {
		return;
	}

	warmupCycles = ((uint32_t)FILTER_SETTLE_FRAMES + (uint32_t)length - 1U) / (uint32_t)length;

	for (uint32_t cycle = 0U; cycle < warmupCycles; cycle++) {
		for (uint32_t i = 0U; i < (uint32_t)length; i++) {
			float x = (float)(int16_t)inMono[i];
			(void)processBiquadSample(&state, x);
		}
	}

	for (uint32_t i = 0U; i < (uint32_t)length; i++) {
		float x = (float)(int16_t)inMono[i];
		float y = processBiquadSample(&state, x);
		outMono[i] = floatToSignedPcm16(y);
	}
}
