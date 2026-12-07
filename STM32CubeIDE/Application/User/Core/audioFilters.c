/*
 * audioFilters.c
 *
 *  Created on: 30 de nov. de 2026
 *      Author: isabe
 */

#include "audioFilters.h"

/* Amostras por canal para o transitório cair abaixo de 1 LSB (fs = 96 kHz, fc = 400 Hz). */
#define FILTER_SETTLE_FRAMES 800U

void applyFilterLowPass400HzStereo(const uint16_t *inStereo, uint16_t *outStereo, uint16_t length) {
	/* fs = 96000 Hz, fc = 400 Hz -> alpha = (2*pi*fc) / (fs + 2*pi*fc) */
	const float alpha = 0.0255106f;
	float yL = 0.0f;
	float yR = 0.0f;
	uint16_t frames;
	uint16_t warmupCycles;

	if (length < 2U) {
		return;
	}

	frames = length / 2U;
	warmupCycles = (uint16_t) ((FILTER_SETTLE_FRAMES + frames - 1U) / frames);

	/* O DMA repete este buffer. Roda ciclos inteiros sem gravar, para o ciclo
	 * gravado já estar em regime e a emenda do loop não ter degrau. */
	for (uint16_t cycle = 0; cycle < warmupCycles; cycle++) {
		for (uint16_t i = 0; i + 1 < length; i += 2) {
			float xL = (float) (int16_t) inStereo[i];
			float xR = (float) (int16_t) inStereo[i + 1];

			yL = yL + alpha * (xL - yL);
			yR = yR + alpha * (xR - yR);
		}
	}

	for (uint16_t i = 0; i + 1 < length; i += 2) {
		float xL = (float) (int16_t) inStereo[i];
		float xR = (float) (int16_t) inStereo[i + 1];

		yL = yL + alpha * (xL - yL);
		yR = yR + alpha * (xR - yR);

		outStereo[i] = (uint16_t) (int16_t) yL;
		outStereo[i + 1] = (uint16_t) (int16_t) yR;
	}
}

void applyFilterLowPass400HzMono(const uint16_t *inMono, uint16_t *outMono, uint16_t length) {
	/* fs = 96000 Hz, fc = 400 Hz -> alpha = (2*pi*fc) / (fs + 2*pi*fc) */
	const float alpha = 0.0255106f;
	float y = 0.0f;
	uint16_t warmupCycles;

	if (length == 0U) {
		return;
	}

	warmupCycles = (uint16_t) ((FILTER_SETTLE_FRAMES + length - 1U) / length);

	for (uint16_t cycle = 0; cycle < warmupCycles; cycle++) {
		for (uint16_t i = 0; i < length; i++) {
			float x = (float) (int16_t) inMono[i];

			y = y + alpha * (x - y);
		}
	}

	for (uint16_t i = 0; i < length; i++) {
		float x = (float) (int16_t) inMono[i];

		y = y + alpha * (x - y);

		outMono[i] = (uint16_t) (int16_t) y;
	}
}
