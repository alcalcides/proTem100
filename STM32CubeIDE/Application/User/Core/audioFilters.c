/*
 * audioFilters.c
 *
 *  Created on: 30 de nov. de 2026
 *      Author: isabe
 */

#include "audioFiles.h"

void applyFilterLowPass400HzStereo(const uint16_t *inStereo,	uint16_t *outStereo, uint16_t lengthHalfwords) {
	/* fs = 96000 Hz, fc = 400 Hz -> alpha = (2*pi*fc) / (fs + 2*pi*fc) */
	const float alpha = 0.0255106f;
	float yL = 0.0f;
	float yR = 0.0f;

	for (uint16_t i = 0; i + 1 < lengthHalfwords; i += 2) {
		float xL = (float) (int16_t) inStereo[i];
		float xR = (float) (int16_t) inStereo[i + 1];

		yL = yL + alpha * (xL - yL);
		yR = yR + alpha * (xR - yR);

		outStereo[i] = (uint16_t) (int16_t) yL;
		outStereo[i + 1] = (uint16_t) (int16_t) yR;
	}
}
