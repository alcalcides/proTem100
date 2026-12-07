#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audioFilters.h"
#include "audioSynth.h"
#include "audio_signals.h"

#define TEST_FS_HZ 48000.0
#define TEST_FC_HZ 100.0
#define TEST_PI    3.14159265358979323846
#define FFT_SIZE   65536U

typedef struct {
	const char *id;
	double freqHz;
	uint8_t isStereo;
} TrackExpectation;

static double analyticalSecondOrderGainDb(double freqHz, double fcHz, int isHighPass) {
	double k = tan(TEST_PI * fcHz / TEST_FS_HZ);
	double q = 1.0 / sqrt(2.0);
	double norm = 1.0 / (1.0 + k / q + k * k);
	double b0 = isHighPass ? norm : (k * k * norm);
	double b1 = isHighPass ? (-2.0 * norm) : (2.0 * b0);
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

static double analyticalButterworthGainDb(double freqHz) {
	return analyticalSecondOrderGainDb(freqHz, TEST_FC_HZ, 0);
}

static double analyticalBpfGainDb(double freqHz) {
	return analyticalSecondOrderGainDb(freqHz, 300.0, 1) + analyticalSecondOrderGainDb(freqHz, 3400.0, 0);
}

static double parseTrackFreqHz(const char *id) {
	return strtod(id, NULL);
}

static void generateStereoSine(uint16_t *outStereo, uint16_t frames, double freqHz) {
	for (uint16_t n = 0U; n < frames; n++) {
		double angle = 2.0 * TEST_PI * freqHz * (double)n / TEST_FS_HZ;
		uint16_t sample = (uint16_t)(int16_t)llround(32767.0 * sin(angle));
		outStereo[2U * n] = sample;
		outStereo[2U * n + 1U] = sample;
	}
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
	uint8_t sineCount = (uint8_t)(sizeof(expected) / sizeof(expected[0]));
	assert(PLAYLIST_COUNT == (uint8_t)(sineCount + 1U));

	for (uint8_t idx = 0U; idx < sineCount; idx++) {
		const audioTrack_t *track = &playList[idx];
		uint16_t frames;

		assert(track->id != NULL);
		assert(strcmp(track->id, expected[idx].id) == 0);
		assert(track->data != NULL);
		assert(track->length > 0U);
		assert(track->isStereo == expected[idx].isStereo);
		assert(track->type == AUDIO_TRACK_PCM_LOOP);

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

	const audioTrack_t *chiptune = &playList[sineCount];
	assert(strcmp(chiptune->id, "Chiptune8Bit") == 0);
	assert(chiptune->data == NULL);
	assert(chiptune->length == AUDIO_STREAM_BUFFER_LEN);
	assert(chiptune->isStereo == 1U);
	assert(chiptune->type == AUDIO_TRACK_SYNTH_CHIPTUNE);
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

		if ((track->type != AUDIO_TRACK_PCM_LOOP) || !track->isStereo) {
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

static void testFilterCatalogAndInvalidIds(void) {
	uint16_t inBuf[4] = {0x1234U, 0x1234U, 0x5678U, 0x5678U};
	uint16_t outBuf[4] = {0xAAAAU, 0xBBBBU, 0xCCCCU, 0xDDDDU};
	AudioFilterStreamState invalidStream;

	assert(FILTER_COUNT == AUDIO_FILTER_COUNT);
	assert(FILTER_COUNT == 3U);
	assert(strcmp(filterList[AUDIO_FILTER_LPF_100HZ].id, "LPF_100Hz") == 0);
	assert(filterList[AUDIO_FILTER_LPF_100HZ].numSections == 1U);
	assert(filterList[AUDIO_FILTER_LPF_100HZ].settleFrames == 2400U);

	assert(strcmp(filterList[AUDIO_FILTER_HPF_1000HZ].id, "HPF_1000Hz") == 0);
	assert(filterList[AUDIO_FILTER_HPF_1000HZ].numSections == 1U);
	assert(filterList[AUDIO_FILTER_HPF_1000HZ].settleFrames == 960U);

	assert(strcmp(filterList[AUDIO_FILTER_BPF_300_3400HZ].id, "BPF_300_3400Hz") == 0);
	assert(filterList[AUDIO_FILTER_BPF_300_3400HZ].numSections == 2U);
	assert(filterList[AUDIO_FILTER_BPF_300_3400HZ].settleFrames == 1920U);

	assert(audioFilterGetSpec(AUDIO_FILTER_LPF_100HZ) == &filterList[0]);
	assert(audioFilterGetSpec(AUDIO_FILTER_HPF_1000HZ) == &filterList[1]);
	assert(audioFilterGetSpec(AUDIO_FILTER_BPF_300_3400HZ) == &filterList[2]);
	assert(audioFilterGetSpec((AudioFilterId)3U) == NULL);
	assert(audioFilterGetSpec((AudioFilterId)-1) == NULL);

	applyAudioFilterStereo((AudioFilterId)99U, inBuf, outBuf, 4U);
	applyAudioFilterMono((AudioFilterId)99U, inBuf, outBuf, 2U);
	audioFilterStreamReset(&invalidStream, (AudioFilterId)99U, 1U);
	audioFilterStreamProcessStereo(&invalidStream, inBuf, outBuf, 4U, 1U);

	assert(outBuf[0] == 0xAAAAU);
	assert(outBuf[1] == 0xBBBBU);
	assert(outBuf[2] == 0xCCCCU);
	assert(outBuf[3] == 0xDDDDU);
}

static void testHighPass1000HzResponse(void) {
	uint16_t outBuf[AUDIO_MAX_STEREO_LEN];
	uint16_t tone1000In[96];
	uint16_t tone1000Out[96];
	uint16_t outMono100[AUDIO_100HZ_MONO_LEN];
	uint16_t outMono12k[AUDIO_12000HZ_MONO_LEN];

	for (uint8_t idx = 0U; idx < PLAYLIST_COUNT; idx++) {
		const audioTrack_t *track = &playList[idx];
		double freqHz = parseTrackFreqHz(track->id);
		double theoryDb = analyticalSecondOrderGainDb(freqHz, 1000.0, 1);
		double sumInSq = 0.0;
		double sumOutSq = 0.0;
		double sumOut = 0.0;
		uint16_t frames;
		int32_t maxStep = 0;
		int32_t wrapJump;

		if ((track->type != AUDIO_TRACK_PCM_LOOP) || !track->isStereo) {
			continue;
		}

		memset(outBuf, 0, sizeof(outBuf));
		applyAudioFilterStereo(AUDIO_FILTER_HPF_1000HZ, track->data, outBuf, track->length);
		frames = (uint16_t)(track->length / 2U);

		for (uint16_t n = 0U; n < frames; n++) {
			int16_t inL = (int16_t)track->data[2U * n];
			int16_t outL = (int16_t)outBuf[2U * n];
			int16_t outR = (int16_t)outBuf[2U * n + 1U];
			assert(outL == outR);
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

		double measDb = 10.0 * log10(sumOutSq / sumInSq);
		if (freqHz >= 150.0) {
			assert(fabs(measDb - theoryDb) <= 0.05);
		} else {
			assert(measDb <= -39.0);
			assert(fabs(measDb - theoryDb) <= 0.25);
		}
	}

	/* Confere corte exato de -3,01 dB em 1000 Hz (48 quadros = 1 periodo completo a 48 kHz) */
	generateStereoSine(tone1000In, 48U, 1000.0);
	applyAudioFilterStereo(AUDIO_FILTER_HPF_1000HZ, tone1000In, tone1000Out, 96U);
	double sumIn = 0.0;
	double sumOut = 0.0;
	for (uint16_t n = 0U; n < 48U; n++) {
		double xi = (double)(int16_t)tone1000In[2U * n];
		double yo = (double)(int16_t)tone1000Out[2U * n];
		sumIn += xi * xi;
		sumOut += yo * yo;
	}
	assert(fabs(10.0 * log10(sumOut / sumIn) - (-3.01)) <= 0.05);

	applyAudioFilterStereo(AUDIO_FILTER_HPF_1000HZ, audio_tone_100hz_flash, outBuf, AUDIO_100HZ_LEN);
	applyAudioFilterMono(AUDIO_FILTER_HPF_1000HZ, audio_tone_100hz_mono_flash, outMono100, AUDIO_100HZ_MONO_LEN);
	for (uint16_t i = 0U; i < AUDIO_100HZ_MONO_LEN; i++) {
		assert(outBuf[2U * i] == outMono100[i]);
		assert(outBuf[2U * i + 1U] == outMono100[i]);
	}

	applyAudioFilterStereo(AUDIO_FILTER_HPF_1000HZ, audio_tone_12000hz_flash, outBuf, AUDIO_12000HZ_LEN);
	applyAudioFilterMono(AUDIO_FILTER_HPF_1000HZ, audio_tone_12000hz_mono_flash, outMono12k, AUDIO_12000HZ_MONO_LEN);
	for (uint16_t i = 0U; i < AUDIO_12000HZ_MONO_LEN; i++) {
		assert(outBuf[2U * i] == outMono12k[i]);
		assert(outBuf[2U * i + 1U] == outMono12k[i]);
	}
}

static void testBandPass300To3400HzResponse(void) {
	uint16_t outBuf[AUDIO_MAX_STEREO_LEN];
	uint16_t tone3400In[480];
	uint16_t tone3400Out[480];
	uint16_t outMono100[AUDIO_100HZ_MONO_LEN];
	uint16_t outMono12k[AUDIO_12000HZ_MONO_LEN];

	for (uint8_t idx = 0U; idx < PLAYLIST_COUNT; idx++) {
		const audioTrack_t *track = &playList[idx];
		double freqHz = parseTrackFreqHz(track->id);
		double theoryDb = analyticalBpfGainDb(freqHz);
		double sumInSq = 0.0;
		double sumOutSq = 0.0;
		double sumOut = 0.0;
		uint16_t frames;
		int32_t maxStep = 0;
		int32_t wrapJump;

		if ((track->type != AUDIO_TRACK_PCM_LOOP) || !track->isStereo) {
			continue;
		}

		memset(outBuf, 0, sizeof(outBuf));
		applyAudioFilterStereo(AUDIO_FILTER_BPF_300_3400HZ, track->data, outBuf, track->length);
		frames = (uint16_t)(track->length / 2U);

		for (uint16_t n = 0U; n < frames; n++) {
			int16_t inL = (int16_t)track->data[2U * n];
			int16_t outL = (int16_t)outBuf[2U * n];
			int16_t outR = (int16_t)outBuf[2U * n + 1U];
			assert(outL == outR);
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

		double measDb = 10.0 * log10(sumOutSq / sumInSq);
		if (freqHz <= 120.0) {
			assert(measDb <= -19.0);
			assert(fabs(measDb - theoryDb) <= 0.15);
		} else if (freqHz <= 3400.0) {
			assert(fabs(measDb - theoryDb) <= 0.05);
			if (fabs(freqHz - 300.0) < 0.5) {
				assert(fabs(measDb - (-3.01)) <= 0.05);
			}
			if ((fabs(freqHz - 800.0) < 0.5) || (fabs(freqHz - 1600.0) < 0.5)) {
				assert(measDb >= -0.25);
			}
		} else {
			assert(fabs(measDb - theoryDb) <= 0.15);
			if (fabs(freqHz - 12000.0) < 0.5) {
				assert(measDb <= -25.0);
			}
		}
	}

	/* 240 quadros formam exatamente 17 ciclos completos de 3400 Hz a 48 kHz */
	generateStereoSine(tone3400In, 240U, 3400.0);
	applyAudioFilterStereo(AUDIO_FILTER_BPF_300_3400HZ, tone3400In, tone3400Out, 480U);
	double sumIn = 0.0;
	double sumOut = 0.0;
	for (uint16_t n = 0U; n < 240U; n++) {
		double xi = (double)(int16_t)tone3400In[2U * n];
		double yo = (double)(int16_t)tone3400Out[2U * n];
		sumIn += xi * xi;
		sumOut += yo * yo;
	}
	assert(fabs(10.0 * log10(sumOut / sumIn) - analyticalBpfGainDb(3400.0)) <= 0.05);

	applyAudioFilterStereo(AUDIO_FILTER_BPF_300_3400HZ, audio_tone_100hz_flash, outBuf, AUDIO_100HZ_LEN);
	applyAudioFilterMono(AUDIO_FILTER_BPF_300_3400HZ, audio_tone_100hz_mono_flash, outMono100, AUDIO_100HZ_MONO_LEN);
	for (uint16_t i = 0U; i < AUDIO_100HZ_MONO_LEN; i++) {
		assert(outBuf[2U * i] == outMono100[i]);
		assert(outBuf[2U * i + 1U] == outMono100[i]);
	}

	applyAudioFilterStereo(AUDIO_FILTER_BPF_300_3400HZ, audio_tone_12000hz_flash, outBuf, AUDIO_12000HZ_LEN);
	applyAudioFilterMono(AUDIO_FILTER_BPF_300_3400HZ, audio_tone_12000hz_mono_flash, outMono12k, AUDIO_12000HZ_MONO_LEN);
	for (uint16_t i = 0U; i < AUDIO_12000HZ_MONO_LEN; i++) {
		assert(outBuf[2U * i] == outMono12k[i]);
		assert(outBuf[2U * i + 1U] == outMono12k[i]);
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

static void radix2Fft(double *re, double *im, uint32_t n) {
	for (uint32_t i = 1U, j = 0U; i < n; i++) {
		uint32_t bit = n >> 1U;
		for (; (j & bit) != 0U; bit >>= 1U) {
			j ^= bit;
		}
		j ^= bit;
		if (i < j) {
			double tmpRe = re[i];
			double tmpIm = im[i];
			re[i] = re[j];
			im[i] = im[j];
			re[j] = tmpRe;
			im[j] = tmpIm;
		}
	}

	for (uint32_t len = 2U; len <= n; len <<= 1U) {
		double ang = -2.0 * TEST_PI / (double)len;
		double wLenRe = cos(ang);
		double wLenIm = sin(ang);
		for (uint32_t i = 0U; i < n; i += len) {
			double wRe = 1.0;
			double wIm = 0.0;
			for (uint32_t j = 0U; j < (len / 2U); j++) {
				double uRe = re[i + j];
				double uIm = im[i + j];
				double vRe = re[i + j + len / 2U] * wRe - im[i + j + len / 2U] * wIm;
				double vIm = re[i + j + len / 2U] * wIm + im[i + j + len / 2U] * wRe;
				re[i + j] = uRe + vRe;
				im[i + j] = uIm + vIm;
				re[i + j + len / 2U] = uRe - vRe;
				im[i + j + len / 2U] = uIm - vIm;
				double nextRe = wRe * wLenRe - wIm * wLenIm;
				wIm = wRe * wLenIm + wIm * wLenRe;
				wRe = nextRe;
			}
		}
	}
}

static void measureChiptuneBandRatios(
		AudioFilterId filterId,
		uint8_t filterEnabled,
		double *subPct,
		double *midPct,
		double *highPct,
		int32_t *outMaxAbs) {
	static double fftRe[FFT_SIZE];
	static double fftIm[FFT_SIZE];
	static uint16_t rawChunk[AUDIO_STREAM_HALF_LEN];
	static uint16_t filtChunk[AUDIO_STREAM_HALF_LEN];
	ChiptuneSynthState synth;
	AudioFilterStreamState streamFilter;
	uint32_t chunkFrames = AUDIO_STREAM_HALF_LEN / 2U;
	uint32_t frameCursor = 0U;
	int32_t maxAbs = 0;

	chiptuneSynthReset(&synth);
	audioFilterStreamReset(&streamFilter, filterId, filterEnabled);

	while (frameCursor < FFT_SIZE) {
		uint32_t take = FFT_SIZE - frameCursor;
		if (take > chunkFrames) {
			take = chunkFrames;
		}
		chiptuneSynthFillStereo(&synth, rawChunk, AUDIO_STREAM_HALF_LEN);
		if (filterEnabled != 0U) {
			audioFilterStreamProcessStereo(&streamFilter, rawChunk, filtChunk, AUDIO_STREAM_HALF_LEN, 1U);
		} else {
			memcpy(filtChunk, rawChunk, sizeof(filtChunk));
		}

		for (uint32_t f = 0U; f < take; f++) {
			int16_t l = (int16_t)filtChunk[2U * f];
			int16_t r = (int16_t)filtChunk[2U * f + 1U];
			assert(l == r);
			if (abs((int32_t)l) > maxAbs) {
				maxAbs = abs((int32_t)l);
			}
			fftRe[frameCursor + f] = (double)l;
			fftIm[frameCursor + f] = 0.0;
		}
		frameCursor += take;
	}

	radix2Fft(fftRe, fftIm, FFT_SIZE);

	double totalEnergy = 0.0;
	double subEnergy = 0.0;
	double midEnergy = 0.0;
	double highEnergy = 0.0;
	for (uint32_t bin = 1U; bin <= (FFT_SIZE / 2U); bin++) {
		double freqHz = (double)bin * TEST_FS_HZ / (double)FFT_SIZE;
		double power = fftRe[bin] * fftRe[bin] + fftIm[bin] * fftIm[bin];
		totalEnergy += power;
		if (freqHz <= 120.0) {
			subEnergy += power;
		}
		if ((freqHz >= 300.0) && (freqHz <= 3400.0)) {
			midEnergy += power;
		}
		if (freqHz >= 1000.0) {
			highEnergy += power;
		}
	}

	assert(totalEnergy > 0.0);
	*subPct = 100.0 * subEnergy / totalEnergy;
	*midPct = 100.0 * midEnergy / totalEnergy;
	*highPct = 100.0 * highEnergy / totalEnergy;
	*outMaxAbs = maxAbs;
}

static void testChiptuneSynthAndLiveFilterStreaming(void) {
	ChiptuneSynthState synth;
	uint16_t rawChunk[AUDIO_STREAM_HALF_LEN];
	uint32_t totalChunks = (CHIPTUNE_SCORE_STEPS * CHIPTUNE_STEP_SAMPLES) / (AUDIO_STREAM_HALF_LEN / 2U);
	int32_t fullMaxAbs = 0;
	double fullSum = 0.0;
	double fullSumSq = 0.0;
	uint64_t totalFrames = 0U;

	chiptuneSynthReset(&synth);
	for (uint32_t c = 0U; c < totalChunks; c++) {
		chiptuneSynthFillStereo(&synth, rawChunk, AUDIO_STREAM_HALF_LEN);
		for (uint32_t i = 0U; i < AUDIO_STREAM_HALF_LEN; i += 2U) {
			int16_t l = (int16_t)rawChunk[i];
			int16_t r = (int16_t)rawChunk[i + 1U];
			assert(l == r);
			if (abs((int32_t)l) > fullMaxAbs) {
				fullMaxAbs = abs((int32_t)l);
			}
			fullSum += (double)l;
			fullSumSq += (double)l * (double)l;
			totalFrames++;
		}
	}
	assert(synth.stepIndex == 0U);
	assert(synth.sampleInStep == 0U);
	assert((fullMaxAbs > 15000) && (fullMaxAbs < 32767));
	assert(fabs(fullSum / (double)totalFrames) < 100.0);
	assert(sqrt(fullSumSq / (double)totalFrames) > 3500.0);

	double bypassSub = 0.0, bypassMid = 0.0, bypassHigh = 0.0;
	double lpfSub = 0.0, lpfMid = 0.0, lpfHigh = 0.0;
	double hpfSub = 0.0, hpfMid = 0.0, hpfHigh = 0.0;
	double bpfSub = 0.0, bpfMid = 0.0, bpfHigh = 0.0;
	int32_t bypassMax = 0, lpfMax = 0, hpfMax = 0, bpfMax = 0;

	measureChiptuneBandRatios(AUDIO_FILTER_LPF_100HZ, 0U, &bypassSub, &bypassMid, &bypassHigh, &bypassMax);
	measureChiptuneBandRatios(AUDIO_FILTER_LPF_100HZ, 1U, &lpfSub, &lpfMid, &lpfHigh, &lpfMax);
	measureChiptuneBandRatios(AUDIO_FILTER_HPF_1000HZ, 1U, &hpfSub, &hpfMid, &hpfHigh, &hpfMax);
	measureChiptuneBandRatios(AUDIO_FILTER_BPF_300_3400HZ, 1U, &bpfSub, &bpfMid, &bpfHigh, &bpfMax);

	assert((bypassSub > 30.0) && (bypassMid > 15.0) && (bypassHigh > 8.0));
	assert((lpfSub > 95.0) && (lpfHigh < 1.0));
	assert((hpfSub < 1.0) && (hpfHigh > 70.0));
	assert((bpfMid > 85.0) && (bpfSub < 5.0));
	assert((bypassMax < 32767) && (lpfMax < 32767) && (hpfMax < 32767) && (bpfMax < 32767));

	/* Valida crossfade ao vivo bypass <-> filtro e paridade bit a bit no modo in-place */
	AudioFilterStreamState fsOut;
	AudioFilterStreamState fsInPlace;
	uint16_t outChunk[AUDIO_STREAM_HALF_LEN];
	uint16_t inPlaceChunk[AUDIO_STREAM_HALF_LEN];

	chiptuneSynthReset(&synth);
	audioFilterStreamReset(&fsOut, AUDIO_FILTER_HPF_1000HZ, 0U);
	audioFilterStreamReset(&fsInPlace, AUDIO_FILTER_HPF_1000HZ, 0U);

	for (uint32_t c = 0U; c < 4U; c++) {
		chiptuneSynthFillStereo(&synth, rawChunk, AUDIO_STREAM_HALF_LEN);
		memcpy(inPlaceChunk, rawChunk, sizeof(rawChunk));
		audioFilterStreamProcessStereo(&fsOut, rawChunk, outChunk, AUDIO_STREAM_HALF_LEN, 0U);
		audioFilterStreamProcessStereo(&fsInPlace, inPlaceChunk, inPlaceChunk, AUDIO_STREAM_HALF_LEN, 0U);
		assert(fsOut.wetMix == 0.0f);
		assert(memcmp(outChunk, rawChunk, sizeof(rawChunk)) == 0);
		assert(memcmp(inPlaceChunk, outChunk, sizeof(outChunk)) == 0);
	}

	/* Passo de 64 quadros confirma wetMix intermediario exato = 64/256 = 0,25 */
	chiptuneSynthFillStereo(&synth, rawChunk, 128U);
	memcpy(inPlaceChunk, rawChunk, 128U * sizeof(uint16_t));
	audioFilterStreamProcessStereo(&fsOut, rawChunk, outChunk, 128U, 1U);
	audioFilterStreamProcessStereo(&fsInPlace, inPlaceChunk, inPlaceChunk, 128U, 1U);
	assert(fabsf(fsOut.wetMix - 0.25f) < 1e-5f);
	assert(memcmp(inPlaceChunk, outChunk, 128U * sizeof(uint16_t)) == 0);

	/* Bloco de 600 quadros completa a rampa ate atingir exatamente 1,0 */
	chiptuneSynthFillStereo(&synth, rawChunk, AUDIO_STREAM_HALF_LEN);
	memcpy(inPlaceChunk, rawChunk, sizeof(rawChunk));
	audioFilterStreamProcessStereo(&fsOut, rawChunk, outChunk, AUDIO_STREAM_HALF_LEN, 1U);
	audioFilterStreamProcessStereo(&fsInPlace, inPlaceChunk, inPlaceChunk, AUDIO_STREAM_HALF_LEN, 1U);
	assert(fsOut.wetMix == 1.0f);
	assert(memcmp(inPlaceChunk, outChunk, sizeof(outChunk)) == 0);

	/* Ao desligar o filtro, wetMix retorna para 0,0 e restaura bypass exato */
	chiptuneSynthFillStereo(&synth, rawChunk, AUDIO_STREAM_HALF_LEN);
	memcpy(inPlaceChunk, rawChunk, sizeof(rawChunk));
	audioFilterStreamProcessStereo(&fsOut, rawChunk, outChunk, AUDIO_STREAM_HALF_LEN, 0U);
	audioFilterStreamProcessStereo(&fsInPlace, inPlaceChunk, inPlaceChunk, AUDIO_STREAM_HALF_LEN, 0U);
	assert(fsOut.wetMix == 0.0f);
	assert(memcmp(outChunk + 512U, rawChunk + 512U, (AUDIO_STREAM_HALF_LEN - 512U) * sizeof(uint16_t)) == 0);
	assert(memcmp(inPlaceChunk, outChunk, sizeof(outChunk)) == 0);
}

int main(void) {
	testPlaylistIntegrityAndSineAccuracy();
	testButterworthFrequencyResponseAndContinuity();
	testFilterCatalogAndInvalidIds();
	testHighPass1000HzResponse();
	testBandPass300To3400HzResponse();
	testStereoAndMonoFilterParity();
	testSaturationClampingOnSquareStep();
	testFilterEdgeCases();
	testInPlaceAliasingAndLargeLengthNoOverflow();
	testChiptuneSynthAndLiveFilterStreaming();
	printf("test_audio_dsp: all assertions passed.\n");
	return 0;
}
