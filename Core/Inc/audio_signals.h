#ifndef APPLICATION_USER_CORE_AUDIO_SIGNALS_H_
#define APPLICATION_USER_CORE_AUDIO_SIGNALS_H_

#include <stdint.h>

#define AUDIO_40HZ_LEN 2400U
#define AUDIO_50HZ_LEN 1920U
#define AUDIO_60HZ_LEN 1600U
#define AUDIO_80HZ_LEN 1200U
#define AUDIO_100HZ_LEN 960U
#define AUDIO_150HZ_LEN 640U
#define AUDIO_200HZ_LEN 480U
#define AUDIO_300HZ_LEN 320U
#define AUDIO_400HZ_LEN 240U
#define AUDIO_800HZ_LEN 120U
#define AUDIO_1600HZ_LEN 60U
#define AUDIO_6000HZ_LEN 16U
#define AUDIO_12000HZ_LEN 8U
#define AUDIO_100HZ_MONO_LEN 480U
#define AUDIO_12000HZ_MONO_LEN 4U
#define AUDIO_MAX_STEREO_LEN AUDIO_40HZ_LEN
/* Buffer ping-pong de 2400 meias-palavras (1200 por metade = 600 quadros estereo = 12,5 ms a 48 kHz) */
#define AUDIO_STREAM_BUFFER_LEN AUDIO_MAX_STEREO_LEN
#define AUDIO_STREAM_HALF_LEN (AUDIO_STREAM_BUFFER_LEN / 2U)

extern const uint16_t audio_tone_40hz_flash[AUDIO_40HZ_LEN];
extern const uint16_t audio_tone_50hz_flash[AUDIO_50HZ_LEN];
extern const uint16_t audio_tone_60hz_flash[AUDIO_60HZ_LEN];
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
extern const uint16_t audio_tone_100hz_mono_flash[AUDIO_100HZ_MONO_LEN];
extern const uint16_t audio_tone_12000hz_mono_flash[AUDIO_12000HZ_MONO_LEN];

/* Faixas 0..14 reproduzem loop PCM estatico da Flash; faixa 15 executa sintese em streaming DMA ping-pong */
typedef enum {
	AUDIO_TRACK_PCM_LOOP = 0U,
	AUDIO_TRACK_SYNTH_CHIPTUNE = 1U
} AudioTrackType;

typedef struct {
	const char *id;
	const uint16_t *data;
	uint16_t length;
	uint8_t isStereo;
	AudioTrackType type;
} audioTrack_t;

extern const audioTrack_t playList[];
extern const uint8_t PLAYLIST_COUNT;

#endif
