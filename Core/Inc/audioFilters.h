#ifndef APPLICATION_USER_CORE_AUDIO_FILTERS_H_
#define APPLICATION_USER_CORE_AUDIO_FILTERS_H_

#include <stdint.h>

#define AUDIO_FILTER_MAX_SECTIONS 2U

typedef enum {
	AUDIO_FILTER_LPF_100HZ = 0U,
	AUDIO_FILTER_HPF_1000HZ = 1U,
	AUDIO_FILTER_BPF_300_3400HZ = 2U,
	AUDIO_FILTER_COUNT = 3U
} AudioFilterId;

typedef struct {
	float b0;
	float b1;
	float b2;
	float a1;
	float a2;
} BiquadCoeffs;

typedef struct {
	float z1;
	float z2;
} BiquadState;

typedef struct {
	const char *id;
	const BiquadCoeffs *sections;
	uint8_t numSections;
	uint32_t settleFrames;
} AudioFilterSpec;

typedef struct {
	AudioFilterId filterId;
	BiquadState left[AUDIO_FILTER_MAX_SECTIONS];
	BiquadState right[AUDIO_FILTER_MAX_SECTIONS];
	float wetMix;
} AudioFilterStreamState;

extern const AudioFilterSpec filterList[];
extern const uint8_t FILTER_COUNT;

const AudioFilterSpec *audioFilterGetSpec(AudioFilterId filterId);
void audioFilterStreamReset(AudioFilterStreamState *streamState, AudioFilterId filterId, uint8_t initialEnabled);
void audioFilterStreamProcessStereo(AudioFilterStreamState *streamState, const uint16_t *inStereo, uint16_t *outStereo, uint16_t lengthHalfwords, uint8_t filterEnabled);
void applyAudioFilterStereo(AudioFilterId filterId, const uint16_t *inStereo, uint16_t *outStereo, uint16_t lengthHalfwords);
void applyAudioFilterMono(AudioFilterId filterId, const uint16_t *inMono, uint16_t *outMono, uint16_t length);

void applyFilterButterworthLowPass100HzStereo(const uint16_t *inStereo, uint16_t *outStereo, uint16_t lengthHalfwords);
void applyFilterButterworthLowPass100HzMono(const uint16_t *inMono, uint16_t *outMono, uint16_t length);

#endif
