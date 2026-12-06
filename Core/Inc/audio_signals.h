/*
 * audio_signals.h
 *
 *  Created on: 23 de nov. de 2026
 *      Author: isabe
 */

#ifndef APPLICATION_USER_CORE_AUDIO_SIGNALS_H_
#define APPLICATION_USER_CORE_AUDIO_SIGNALS_H_



#include <stdint.h>

/* Quantidade de half-words (uint16_t) em estéreo (L/R) para fs = 96 kHz */
#define AUDIO_80HZ_LEN			2400U
#define AUDIO_100HZ_LEN   		1920U
#define AUDIO_150HZ_LEN   		1280U
#define AUDIO_200HZ_LEN   		960U
#define AUDIO_300HZ_LEN   		640U
#define AUDIO_400HZ_LEN   		480U
#define AUDIO_800HZ_LEN   		240U
#define AUDIO_1600HZ_LEN  		120U
#define AUDIO_6000HZ_LEN  		32U
#define AUDIO_12000HZ_LEN       16U
#define AUDIO_12000HZ_MONO_LEN  8U

/* Vetores armazenados na Flash (const) */
extern const uint16_t audio_tone_80hz_flash[AUDIO_80HZ_LEN];
extern const uint16_t audio_tone_100hz_flash[AUDIO_100HZ_LEN];
extern const uint16_t audio_tone_150hz_flash[AUDIO_150HZ_LEN];
extern const uint16_t audio_tone_200hz_flash[AUDIO_200HZ_LEN];
extern const uint16_t audio_tone_300hz_flash[AUDIO_300HZ_LEN];
extern const uint16_t audio_tone_400hz_flash[AUDIO_400HZ_LEN];
extern const uint16_t audio_tone_800hz_flash[AUDIO_800HZ_LEN];
extern const uint16_t audio_tone_1600hz_flash[AUDIO_1600HZ_LEN];
extern const uint16_t audio_tone_6000hz_flash[AUDIO_6000HZ_LEN];
extern const uint16_t audio_tone_12000hz_flash[AUDIO_12000HZ_LEN];
extern const uint16_t audio_tone_12000hz_mono_flash[AUDIO_12000HZ_MONO_LEN];

typedef struct {
	const char *id;
	const uint16_t *data;
	uint16_t length;
	uint8_t isStereo;
} audioTrack_t;

extern const audioTrack_t playList[];
extern const uint8_t PLAYLIST_COUNT;

#endif /* APPLICATION_USER_CORE_AUDIO_SIGNALS_H_ */
