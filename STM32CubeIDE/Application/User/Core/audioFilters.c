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

static float processBiquadSample(BiquadState *state, float x) {
	float y = BUTTERWORTH_B0 * x + state->z1;
	state->z1 = BUTTERWORTH_B1 * x - BUTTERWORTH_A1 * y + state->z2;
	state->z2 = BUTTERWORTH_B2 * x - BUTTERWORTH_A2 * y;
	return y;
}

static uint16_t floatToSignedPcm16(float sample) {
	float rounded = (sample >= 0.0f) ? (sample + 0.5f) : (sample - 0.5f);
	if (rounded > 32767.0f) {
		return (uint16_t)(int16_t)32767;
	}
	if (rounded < -32768.0f) {
		return (uint16_t)(int16_t)-32768;
	}
	return (uint16_t)(int16_t)rounded;
}

void applyFilterButterworthLowPass100HzStereo(const uint16_t *inStereo, uint16_t *outStereo, uint16_t lengthHalfwords) {
	BiquadState stateL = {0.0f, 0.0f};
	BiquadState stateR = {0.0f, 0.0f};
	uint16_t frames;
	uint16_t usableHalfwords;
	uint16_t warmupCycles;

	if ((inStereo == NULL) || (outStereo == NULL) || (lengthHalfwords < 2U)) {
		return;
	}

	frames = (uint16_t)(lengthHalfwords / 2U);
	usableHalfwords = (uint16_t)(frames * 2U);
	warmupCycles = (uint16_t)((FILTER_SETTLE_FRAMES + frames - 1U) / frames);

	for (uint16_t cycle = 0U; cycle < warmupCycles; cycle++) {
		for (uint16_t i = 0U; i < usableHalfwords; i += 2U) {
			float xL = (float)(int16_t)inStereo[i];
			float xR = (float)(int16_t)inStereo[i + 1U];
			(void)processBiquadSample(&stateL, xL);
			(void)processBiquadSample(&stateR, xR);
		}
	}

	for (uint16_t i = 0U; i < usableHalfwords; i += 2U) {
		float xL = (float)(int16_t)inStereo[i];
		float xR = (float)(int16_t)inStereo[i + 1U];
		float yL = processBiquadSample(&stateL, xL);
		float yR = processBiquadSample(&stateR, xR);
		outStereo[i] = floatToSignedPcm16(yL);
		outStereo[i + 1U] = floatToSignedPcm16(yR);
	}
}

void applyFilterButterworthLowPass100HzMono(const uint16_t *inMono, uint16_t *outMono, uint16_t length) {
	BiquadState state = {0.0f, 0.0f};
	uint16_t warmupCycles;

	if ((inMono == NULL) || (outMono == NULL) || (length == 0U)) {
		return;
	}

	warmupCycles = (uint16_t)((FILTER_SETTLE_FRAMES + length - 1U) / length);

	for (uint16_t cycle = 0U; cycle < warmupCycles; cycle++) {
		for (uint16_t i = 0U; i < length; i++) {
			float x = (float)(int16_t)inMono[i];
			(void)processBiquadSample(&state, x);
		}
	}

	for (uint16_t i = 0U; i < length; i++) {
		float x = (float)(int16_t)inMono[i];
		float y = processBiquadSample(&state, x);
		outMono[i] = floatToSignedPcm16(y);
	}
}
