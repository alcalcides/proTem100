/*
 * audioFilters.c
 *
 *  Created on: 30 de nov. de 2026
 *      Author: isabe
 */

#include "audioFilters.h"

void applyFilterLowPass400HzStereo(const uint16_t *inStereo, uint16_t *outStereo, uint16_t length) {
	/* fs = 96000 Hz, fc = 400 Hz -> alpha = (2*pi*fc) / (fs + 2*pi*fc) */
	const float alpha = 0.0255106f;
	float yL = 0.0f;
	float yR = 0.0f;

	for (uint16_t i = 0; i + 1 < length; i += 2) {
		float xL = (float) (int16_t) inStereo[i];
		float xR = (float) (int16_t) inStereo[i + 1];

		yL = yL + alpha * (xL - yL);
		yR = yR + alpha * (xR - yR);

		outStereo[i] = (uint16_t) (int16_t) yL;
		outStereo[i + 1] = (uint16_t) (int16_t) yR;
	}
}

static float streamYL = 0.0f;
static float streamYR = 0.0f;

void feedFilterLowPass400HzStereo(uint16_t *stereoInOut, uint16_t lengthHalfwords, uint8_t enable) {
	/* Mesma recorrencia de applyFilterLowPass400HzStereo, com estado entre chamadas. */
	const float alpha = 0.0255106f;

	for (uint16_t i = 0; i + 1 < lengthHalfwords; i += 2) {
		float xL = (float) (int16_t) stereoInOut[i];
		float xR = (float) (int16_t) stereoInOut[i + 1];

		streamYL = streamYL + alpha * (xL - streamYL);
		streamYR = streamYR + alpha * (xR - streamYR);

		if (enable) {
			stereoInOut[i] = (uint16_t) (int16_t) streamYL;
			stereoInOut[i + 1] = (uint16_t) (int16_t) streamYR;
		} else {
			streamYL = xL;
			streamYR = xR;
		}
	}
}

void applyFilterLowPass400HzMono(const uint16_t *inMono, uint16_t *outMono, uint16_t length) {
	/* fs = 96000 Hz, fc = 400 Hz -> alpha = (2*pi*fc) / (fs + 2*pi*fc) */
	const float alpha = 0.0255106f;
	float y = 0.0f;

	for (uint16_t i = 0; i < length; i++) {
		float x = (float) (int16_t) inMono[i];

		y = y + alpha * (x - y);

		outMono[i] = (uint16_t) (int16_t) y;
	}
}
