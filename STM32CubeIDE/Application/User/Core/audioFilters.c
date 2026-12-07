#include "audioFilters.h"
#include <stddef.h>

/* 5.33 ms at 48 kHz eliminates clicks when toggling bypass live during streaming */
#define FILTER_CROSSFADE_STEP (1.0f / 256.0f)

/* Bilinear transform Butterworth biquads (fs = 48000 Hz, Q = 1/sqrt(2)) */
static const BiquadCoeffs LPF_100HZ_SECTIONS[1] = {
	{4.24433681e-05f, 8.48867363e-05f, 4.24433681e-05f, -1.98148851f, 0.981658283f}
};

static const BiquadCoeffs HPF_1000HZ_SECTIONS[1] = {
	{9.11586668e-01f, -1.82317334e+00f, 9.11586668e-01f, -1.81534108e+00f, 8.31005589e-01f}
};

/* Cascaded 2nd-order HPF (300 Hz) + LPF (3400 Hz) avoids 4th-order pole sensitivity in float32 */
static const BiquadCoeffs BPF_300_3400HZ_SECTIONS[2] = {
	{9.72613898e-01f, -1.94522780e+00f, 9.72613898e-01f, -1.94447766e+00f, 9.45977936e-01f},
	{3.73403183e-02f, 7.46806367e-02f, 3.73403183e-02f, -1.38389038e+00f, 5.33251649e-01f}
};

const AudioFilterSpec filterList[] = {
	{"LPF_100Hz", LPF_100HZ_SECTIONS, 1U, 2400U},
	{"HPF_1000Hz", HPF_1000HZ_SECTIONS, 1U, 960U},
	{"BPF_300_3400Hz", BPF_300_3400HZ_SECTIONS, 2U, 1920U},
};

const uint8_t FILTER_COUNT = (uint8_t)(sizeof(filterList) / sizeof(filterList[0]));

/* Direct Form II Transposed: y = b0*x + z1; z1 = b1*x - a1*y + z2; z2 = b2*x - a2*y */
static float processBiquadSample(const BiquadCoeffs *c, BiquadState *state, float x) {
	float y = c->b0 * x + state->z1;
	state->z1 = c->b1 * x - c->a1 * y + state->z2;
	state->z2 = c->b2 * x - c->a2 * y;
	return y;
}

static float processCascadeSample(const AudioFilterSpec *spec, BiquadState *states, float x) {
	float y = x;
	for (uint8_t s = 0U; s < spec->numSections; s++) {
		y = processBiquadSample(&spec->sections[s], &states[s], y);
	}
	return y;
}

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

static void resetBiquadStates(BiquadState *states) {
	for (uint8_t s = 0U; s < AUDIO_FILTER_MAX_SECTIONS; s++) {
		states[s].z1 = 0.0f;
		states[s].z2 = 0.0f;
	}
}

const AudioFilterSpec *audioFilterGetSpec(AudioFilterId filterId) {
	uint32_t idx = (uint32_t)filterId;
	if (idx >= (uint32_t)FILTER_COUNT) {
		return NULL;
	}
	if (filterList[idx].numSections > AUDIO_FILTER_MAX_SECTIONS) {
		return NULL;
	}
	return &filterList[idx];
}

void audioFilterStreamReset(AudioFilterStreamState *streamState, AudioFilterId filterId, uint8_t initialEnabled) {
	if (streamState == NULL) {
		return;
	}
	streamState->filterId = filterId;
	streamState->wetMix = (initialEnabled != 0U) ? 1.0f : 0.0f;
	resetBiquadStates(streamState->left);
	resetBiquadStates(streamState->right);
}

void audioFilterStreamProcessStereo(AudioFilterStreamState *streamState, const uint16_t *inStereo, uint16_t *outStereo, uint16_t lengthHalfwords, uint8_t filterEnabled) {
	const AudioFilterSpec *spec;
	uint32_t usableHalfwords;
	float targetMix;

	if ((streamState == NULL) || (inStereo == NULL) || (outStereo == NULL) || (lengthHalfwords < 2U)) {
		return;
	}

	spec = audioFilterGetSpec(streamState->filterId);
	if (spec == NULL) {
		return;
	}

	usableHalfwords = ((uint32_t)lengthHalfwords / 2U) * 2U;
	targetMix = (filterEnabled != 0U) ? 1.0f : 0.0f;

	for (uint32_t i = 0U; i < usableHalfwords; i += 2U) {
		uint16_t rawL = inStereo[i];
		uint16_t rawR = inStereo[i + 1U];
		float xL = (float)(int16_t)rawL;
		float xR = (float)(int16_t)rawR;
		/* Always advance biquad state so enabling the filter never starts from cold zeros */
		float yL = processCascadeSample(spec, streamState->left, xL);
		float yR = processCascadeSample(spec, streamState->right, xR);
		float mix = streamState->wetMix;

		if (mix < targetMix) {
			mix += FILTER_CROSSFADE_STEP;
			if (mix > targetMix) {
				mix = targetMix;
			}
		} else if (mix > targetMix) {
			mix -= FILTER_CROSSFADE_STEP;
			if (mix < targetMix) {
				mix = targetMix;
			}
		}
		streamState->wetMix = mix;

		if (mix <= 0.0f) {
			outStereo[i] = rawL;
			outStereo[i + 1U] = rawR;
		} else if (mix >= 1.0f) {
			outStereo[i] = floatToSignedPcm16(yL);
			outStereo[i + 1U] = floatToSignedPcm16(yR);
		} else {
			outStereo[i] = floatToSignedPcm16(xL + mix * (yL - xL));
			outStereo[i + 1U] = floatToSignedPcm16(xR + mix * (yR - xR));
		}
	}
}

void applyAudioFilterStereo(AudioFilterId filterId, const uint16_t *inStereo, uint16_t *outStereo, uint16_t lengthHalfwords) {
	const AudioFilterSpec *spec = audioFilterGetSpec(filterId);
	BiquadState stateL[AUDIO_FILTER_MAX_SECTIONS];
	BiquadState stateR[AUDIO_FILTER_MAX_SECTIONS];
	uint32_t frames;
	uint32_t usableHalfwords;
	uint32_t warmupCycles;

	if ((spec == NULL) || (inStereo == NULL) || (outStereo == NULL) || (lengthHalfwords < 2U)) {
		return;
	}

	resetBiquadStates(stateL);
	resetBiquadStates(stateR);

	frames = (uint32_t)lengthHalfwords / 2U;
	usableHalfwords = frames * 2U;
	warmupCycles = (spec->settleFrames + frames - 1U) / frames;

	/* Warm up full loop cycles so circular DMA playback has no wrap-around discontinuity */
	for (uint32_t cycle = 0U; cycle < warmupCycles; cycle++) {
		for (uint32_t i = 0U; i < usableHalfwords; i += 2U) {
			float xL = (float)(int16_t)inStereo[i];
			float xR = (float)(int16_t)inStereo[i + 1U];
			(void)processCascadeSample(spec, stateL, xL);
			(void)processCascadeSample(spec, stateR, xR);
		}
	}

	for (uint32_t i = 0U; i < usableHalfwords; i += 2U) {
		float xL = (float)(int16_t)inStereo[i];
		float xR = (float)(int16_t)inStereo[i + 1U];
		float yL = processCascadeSample(spec, stateL, xL);
		float yR = processCascadeSample(spec, stateR, xR);
		outStereo[i] = floatToSignedPcm16(yL);
		outStereo[i + 1U] = floatToSignedPcm16(yR);
	}
}

void applyAudioFilterMono(AudioFilterId filterId, const uint16_t *inMono, uint16_t *outMono, uint16_t length) {
	const AudioFilterSpec *spec = audioFilterGetSpec(filterId);
	BiquadState state[AUDIO_FILTER_MAX_SECTIONS];
	uint32_t warmupCycles;

	if ((spec == NULL) || (inMono == NULL) || (outMono == NULL) || (length == 0U)) {
		return;
	}

	resetBiquadStates(state);
	warmupCycles = (spec->settleFrames + (uint32_t)length - 1U) / (uint32_t)length;

	for (uint32_t cycle = 0U; cycle < warmupCycles; cycle++) {
		for (uint32_t i = 0U; i < (uint32_t)length; i++) {
			float x = (float)(int16_t)inMono[i];
			(void)processCascadeSample(spec, state, x);
		}
	}

	for (uint32_t i = 0U; i < (uint32_t)length; i++) {
		float x = (float)(int16_t)inMono[i];
		float y = processCascadeSample(spec, state, x);
		outMono[i] = floatToSignedPcm16(y);
	}
}

void applyFilterButterworthLowPass100HzStereo(const uint16_t *inStereo, uint16_t *outStereo, uint16_t lengthHalfwords) {
	applyAudioFilterStereo(AUDIO_FILTER_LPF_100HZ, inStereo, outStereo, lengthHalfwords);
}

void applyFilterButterworthLowPass100HzMono(const uint16_t *inMono, uint16_t *outMono, uint16_t length) {
	applyAudioFilterMono(AUDIO_FILTER_LPF_100HZ, inMono, outMono, length);
}
