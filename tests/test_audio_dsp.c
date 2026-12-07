#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audioFilters.h"
#include "audio_signals.h"

#define TEST_FS_HZ 48000.0
#define TEST_FC_HZ 100.0
#define TEST_PI 3.14159265358979323846

typedef struct {
	const char *id;
	double freqHz;
	uint8_t isStereo;
} TrackExpectation;

static double analyticalButterworthGainDb(double freqHz) {
	double k = tan(TEST_PI * TEST_FC_HZ / TEST_FS_HZ);
	double q = 1.0 / sqrt(2.0);
	double norm = 1.0 / (1.0 + k / q + k * k);
	double b0 = k * k * norm;
	double b1 = 2.0 * b0;
	double b2 = b0;
	double a1 = 2.0 * (k * k - 1.0) * norm;
	double a2 = (1.0 - k / q + k * k) * norm;
	double w = 2.0 * TEST_PI * freqHz / TEST_FS_HZ;
	double c1 = cos(w);
	double s1 = sin(w);
	double c2 = cos(2.0 * w);
	double s2 = sin(2.0 * w);
	double numRe = b0 + b1 * c1 + b2 * c2;
	double numIm = -b1 * s1 - b2 * s2;
	double denRe = 1.0 + a1 * c1 + a2 * c2;
	double denIm = -a1 * s1 - a2 * s2;
	double mag = sqrt((numRe * numRe + numIm * numIm) / (denRe * denRe + denIm * denIm));
	return 20.0 * log10(mag);
}

static double parseTrackFreqHz(const char *id) {
	return strtod(id, NULL);
}

static void testPlaylistIntegrityAndSineAccuracy(void) {
	const TrackExpectation expected[] = {
		{"40Hz", 40.0, 1U},
		{"50Hz", 50.0, 1U},
		{"60Hz", 60.0, 1U},
		{"80Hz", 80.0, 1U},
		{"100Hz", 100.0, 1U},
		{"150Hz", 150.0, 1U},
		{"200Hz", 200.0, 1U},
		{"300Hz", 300.0, 1U},
		{"400Hz", 400.0, 1U},
		{"800Hz", 800.0, 1U},
		{"1600Hz", 1600.0, 1U},
		{"6000Hz", 6000.0, 1U},
		{"12000Hz", 12000.0, 1U},
		{"100HzMono", 100.0, 0U},
		{"12000HzMono", 12000.0, 0U},
	};
	uint8_t expectedCount = (uint8_t)(sizeof(expected) / sizeof(expected[0]));
	assert(PLAYLIST_COUNT == expectedCount);

	for (uint8_t idx = 0U; idx < PLAYLIST_COUNT; idx++) {
		const audioTrack_t *track = &playList[idx];
		uint16_t frames;

		assert(track->id != NULL);
		assert(strcmp(track->id, expected[idx].id) == 0);
		assert(track->data != NULL);
		assert(track->length > 0U);
		assert(track->isStereo == expected[idx].isStereo);

		if (track->isStereo) {
			assert((track->length % 2U) == 0U);
			assert(track->length <= AUDIO_MAX_STEREO_LEN);
			frames = (uint16_t)(track->length / 2U);
		} else {
			assert(track->length <= (AUDIO_MAX_STEREO_LEN / 2U));
			frames = track->length;
		}

		assert((uint32_t)(TEST_FS_HZ / expected[idx].freqHz + 0.5) == frames);

		for (uint16_t n = 0U; n < frames; n++) {
			double angle = 2.0 * TEST_PI * (double)n / (double)frames;
			int32_t ideal = (int32_t)llround(32767.0 * sin(angle));
			int16_t sampleL = track->isStereo ? (int16_t)track->data[2U * n] : (int16_t)track->data[n];
			assert(abs((int32_t)sampleL - ideal) <= 1);
			if (track->isStereo) {
				assert(track->data[2U * n] == track->data[2U * n + 1U]);
			}
		}
	}
}

static void testButterworthFrequencyResponseAndContinuity(void) {
	uint16_t outBuf[AUDIO_MAX_STEREO_LEN];

	for (uint8_t idx = 0U; idx < PLAYLIST_COUNT; idx++) {
		const audioTrack_t *track = &playList[idx];
		double freqHz = parseTrackFreqHz(track->id);
		double theoryDb = analyticalButterworthGainDb(freqHz);
		double sumInSq = 0.0;
		double sumOutSq = 0.0;
		double sumOut = 0.0;
		uint16_t frames;
		int32_t maxOutAbs = 0;
		int32_t maxStep = 0;
		int32_t wrapJump;

		if (!track->isStereo) {
			continue;
		}

		memset(outBuf, 0, sizeof(outBuf));
		applyFilterButterworthLowPass100HzStereo(track->data, outBuf, track->length);
		frames = (uint16_t)(track->length / 2U);

		for (uint16_t n = 0U; n < frames; n++) {
			int16_t inL = (int16_t)track->data[2U * n];
			int16_t outL = (int16_t)outBuf[2U * n];
			int16_t outR = (int16_t)outBuf[2U * n + 1U];
			int32_t absOut = abs((int32_t)outL);

			assert(outL == outR);
			if (absOut > maxOutAbs) {
				maxOutAbs = absOut;
			}
			sumInSq += (double)inL * (double)inL;
			sumOutSq += (double)outL * (double)outL;
			sumOut += (double)outL;

			if (n > 0U) {
				int32_t prevOut = (int32_t)(int16_t)outBuf[2U * (n - 1U)];
				int32_t step = abs((int32_t)outL - prevOut);
				if (step > maxStep) {
					maxStep = step;
				}
			}
		}

		wrapJump = abs((int32_t)(int16_t)outBuf[0] - (int32_t)(int16_t)outBuf[2U * (frames - 1U)]);
		assert(wrapJump <= (maxStep + 2));
		assert(fabs(sumOut / (double)frames) <= 1.0);

		if (freqHz <= 1600.0) {
			double measDb = 10.0 * log10(sumOutSq / sumInSq);
			assert(fabs(measDb - theoryDb) <= 0.05);
			if (fabs(freqHz - 100.0) < 0.5) {
				assert(fabs(measDb - (-3.01)) <= 0.05);
			}
			if (fabs(freqHz - 200.0) < 0.5) {
				assert(fabs(measDb - (-12.31)) <= 0.05);
			}
		} else if (freqHz <= 6000.0) {
			double measDb = 10.0 * log10(sumOutSq / sumInSq);
			assert(fabs(measDb - theoryDb) <= 0.25);
		} else {
			assert(maxOutAbs <= 2);
		}
	}
}

static void testStereoAndMonoFilterParity(void) {
	uint16_t outStereo100[AUDIO_100HZ_LEN];
	uint16_t outMono100[AUDIO_100HZ_MONO_LEN];
	uint16_t outStereo12k[AUDIO_12000HZ_LEN];
	uint16_t outMono12k[AUDIO_12000HZ_MONO_LEN];

	applyFilterButterworthLowPass100HzStereo(audio_tone_100hz_flash, outStereo100, AUDIO_100HZ_LEN);
	applyFilterButterworthLowPass100HzMono(audio_tone_100hz_mono_flash, outMono100, AUDIO_100HZ_MONO_LEN);

	for (uint16_t i = 0U; i < AUDIO_100HZ_MONO_LEN; i++) {
		assert(outStereo100[2U * i] == outMono100[i]);
		assert(outStereo100[2U * i + 1U] == outMono100[i]);
	}

	applyFilterButterworthLowPass100HzStereo(audio_tone_12000hz_flash, outStereo12k, AUDIO_12000HZ_LEN);
	applyFilterButterworthLowPass100HzMono(audio_tone_12000hz_mono_flash, outMono12k, AUDIO_12000HZ_MONO_LEN);

	for (uint16_t i = 0U; i < AUDIO_12000HZ_MONO_LEN; i++) {
		assert(outStereo12k[2U * i] == outMono12k[i]);
		assert(outStereo12k[2U * i + 1U] == outMono12k[i]);
	}
}

static void testSaturationClampingOnSquareStep(void) {
	uint16_t squareIn[2400];
	uint16_t squareOut[2400];
	int32_t maxVal = -32768;
	int32_t minVal = 32767;

	for (uint16_t i = 0U; i < 1200U; i++) {
		squareIn[i] = (uint16_t)(int16_t)-32768;
	}
	for (uint16_t i = 1200U; i < 2400U; i++) {
		squareIn[i] = (uint16_t)(int16_t)32767;
	}

	applyFilterButterworthLowPass100HzMono(squareIn, squareOut, 2400U);

	for (uint16_t i = 1400U; i < 1900U; i++) {
		int16_t s = (int16_t)squareOut[i];
		assert(s > 0);
		if ((int32_t)s > maxVal) {
			maxVal = (int32_t)s;
		}
	}
	for (uint16_t i = 200U; i < 700U; i++) {
		int16_t s = (int16_t)squareOut[i];
		assert(s < 0);
		if ((int32_t)s < minVal) {
			minVal = (int32_t)s;
		}
	}
	assert(maxVal == 32767);
	assert(minVal == -32768);
}

static void testFilterEdgeCases(void) {
	uint16_t inBuf[4] = {0x1234U, 0x1234U, 0x5678U, 0x5678U};
	uint16_t outBuf[4] = {0xAAAAU, 0xBBBBU, 0xCCCCU, 0xDDDDU};

	applyFilterButterworthLowPass100HzStereo(NULL, outBuf, 4U);
	applyFilterButterworthLowPass100HzStereo(inBuf, NULL, 4U);
	applyFilterButterworthLowPass100HzStereo(inBuf, outBuf, 1U);
	applyFilterButterworthLowPass100HzMono(NULL, outBuf, 2U);
	applyFilterButterworthLowPass100HzMono(inBuf, NULL, 2U);
	applyFilterButterworthLowPass100HzMono(inBuf, outBuf, 0U);

	assert(outBuf[0] == 0xAAAAU);
	assert(outBuf[1] == 0xBBBBU);
	assert(outBuf[2] == 0xCCCCU);
	assert(outBuf[3] == 0xDDDDU);

	applyFilterButterworthLowPass100HzStereo(inBuf, outBuf, 3U);
	assert(outBuf[2] == 0xCCCCU);
	assert(outBuf[3] == 0xDDDDU);
}

static void testInPlaceAliasingAndLargeLengthNoOverflow(void) {
	uint16_t separateStereo[AUDIO_100HZ_LEN];
	uint16_t inPlaceStereo[AUDIO_100HZ_LEN];
	uint16_t separateMono[AUDIO_100HZ_MONO_LEN];
	uint16_t inPlaceMono[AUDIO_100HZ_MONO_LEN];
	static uint16_t largeIn[64000U];
	static uint16_t largeOut[64000U];

	memcpy(inPlaceStereo, audio_tone_100hz_flash, sizeof(inPlaceStereo));
	applyFilterButterworthLowPass100HzStereo(audio_tone_100hz_flash, separateStereo, AUDIO_100HZ_LEN);
	applyFilterButterworthLowPass100HzStereo(inPlaceStereo, inPlaceStereo, AUDIO_100HZ_LEN);
	assert(memcmp(separateStereo, inPlaceStereo, sizeof(separateStereo)) == 0);

	memcpy(inPlaceMono, audio_tone_100hz_mono_flash, sizeof(inPlaceMono));
	applyFilterButterworthLowPass100HzMono(audio_tone_100hz_mono_flash, separateMono, AUDIO_100HZ_MONO_LEN);
	applyFilterButterworthLowPass100HzMono(inPlaceMono, inPlaceMono, AUDIO_100HZ_MONO_LEN);
	assert(memcmp(separateMono, inPlaceMono, sizeof(separateMono)) == 0);

	for (uint32_t i = 0U; i < 64000U; i++) {
		largeIn[i] = (uint16_t)(int16_t)10000;
	}
	applyFilterButterworthLowPass100HzMono(largeIn, largeOut, 64000U);
	assert((int16_t)largeOut[0] > 9900);
	assert((int16_t)largeOut[63999U] > 9900);
}

int main(void) {
	testPlaylistIntegrityAndSineAccuracy();
	testButterworthFrequencyResponseAndContinuity();
	testStereoAndMonoFilterParity();
	testSaturationClampingOnSquareStep();
	testFilterEdgeCases();
	testInPlaceAliasingAndLargeLengthNoOverflow();
	printf("test_audio_dsp: all assertions passed.\n");
	return 0;
}
