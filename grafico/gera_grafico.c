/*
 * Programa de PC. O filtro e os tons sao os arquivos da placa,
 * compilados juntos com este main:
 *
 *   gcc -O2 -o gera_grafico.exe gera_grafico.c ^
 *     ..\STM32CubeIDE\Application\User\Core\audioFilters.c ^
 *     ..\STM32CubeIDE\Application\User\Core\audio_signals.c ^
 *     -I..\Core\Inc -lm
 *
 * Gera um WAV sem filtro e outro com uma passagem do filtro
 * para cada tom da flash. Um dump da RAM, se for passado,
 * substitui o WAV filtrado de 6 kHz.
 */

#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <errno.h>

#include "audioFilters.h"
#include "audio_signals.h"

#define FS 96000

typedef struct {
	const char *name;
	const uint16_t *data;
	int length;
	int stereo;
} Tone;

static const Tone tones[] = {
	{ "100hz", audio_tone_100hz_flash, AUDIO_100HZ_LEN, 1 },
	{ "200hz", audio_tone_200hz_flash, AUDIO_200HZ_LEN, 1 },
	{ "400hz", audio_tone_400hz_flash, AUDIO_400HZ_LEN, 1 },
	{ "800hz", audio_tone_800hz_flash, AUDIO_800HZ_LEN, 1 },
	{ "1600hz", audio_tone_1600hz_flash, AUDIO_1600HZ_LEN, 1 },
	{ "6000hz", audio_tone_6000hz_flash, AUDIO_6000HZ_LEN, 1 },
	{ "12000hz", audio_tone_12000hz_flash, AUDIO_12000HZ_LEN, 1 },
	{ "12000hz_mono", audio_tone_12000hz_mono_flash, AUDIO_12000HZ_MONO_LEN, 0 },
};

static int peak_abs(const uint16_t *samples, int count, int stereo)
{
	int peak = 0;
	int step = stereo ? 2 : 1;
	int i;

	for (i = 0; i < count; i += step) {
		int v = (int16_t)samples[i];
		if (v < 0) {
			v = -v;
		}
		if (v > peak) {
			peak = v;
		}
	}
	return peak;
}

static void mono_to_stereo(const uint16_t *mono, uint16_t *stereo, int count)
{
	int i;

	for (i = 0; i < count; i++) {
		stereo[2 * i] = mono[i];
		stereo[2 * i + 1] = mono[i];
	}
}

static void write_wav(const char *path, const uint16_t *block, int halfwords)
{
	FILE *fp;
	int frames = FS;
	int reps;
	int r;
	int i;
	uint32_t data_bytes;
	uint32_t riff_size;
	uint16_t channels = 2;
	uint16_t bits = 16;
	uint32_t rate = FS;
	uint32_t byte_rate;
	uint16_t block_align;
	unsigned char hdr[44];

	reps = frames / (halfwords / 2);
	if (reps < 1) {
		reps = 1;
	}
	data_bytes = (uint32_t)reps * (uint32_t)halfwords * 2u;
	riff_size = 36u + data_bytes;
	byte_rate = rate * channels * (bits / 8);
	block_align = (uint16_t)(channels * (bits / 8));

	memset(hdr, 0, sizeof hdr);
	memcpy(hdr + 0, "RIFF", 4);
	memcpy(hdr + 4, &riff_size, 4);
	memcpy(hdr + 8, "WAVE", 4);
	memcpy(hdr + 12, "fmt ", 4);
	hdr[16] = 16;
	hdr[20] = 1;
	memcpy(hdr + 22, &channels, 2);
	memcpy(hdr + 24, &rate, 4);
	memcpy(hdr + 28, &byte_rate, 4);
	memcpy(hdr + 32, &block_align, 2);
	memcpy(hdr + 34, &bits, 2);
	memcpy(hdr + 36, "data", 4);
	memcpy(hdr + 40, &data_bytes, 4);

	fp = fopen(path, "wb");
	if (fp == NULL) {
		fprintf(stderr, "nao abriu %s (%s)\n", path, strerror(errno));
		exit(1);
	}
	fwrite(hdr, 1, 44, fp);
	for (r = 0; r < reps; r++) {
		for (i = 0; i < halfwords; i++) {
			int16_t s = (int16_t)block[i];
			fwrite(&s, 2, 1, fp);
		}
	}
	fclose(fp);
}

static int load_dump(const char *path, uint16_t *dst, int max_halfwords)
{
	FILE *fp = fopen(path, "r");
	char tok[64];
	int n = 0;

	if (fp == NULL) {
		fprintf(stderr, "nao abriu o dump %s (%s)\n", path, strerror(errno));
		exit(1);
	}
	while (n < max_halfwords && fscanf(fp, "%63s", tok) == 1) {
		char *end = NULL;
		long v;

		if (tok[0] == '0' && (tok[1] == 'x' || tok[1] == 'X')) {
			v = strtol(tok, &end, 16);
		} else {
			v = strtol(tok, &end, 10);
		}
		if (end == tok) {
			continue;
		}
		if (v > 32767) {
			v -= 65536;
		}
		dst[n++] = (uint16_t)(int16_t)v;
	}
	fclose(fp);
	if (n < 2) {
		fprintf(stderr, "dump sem amostras utilizaveis\n");
		exit(1);
	}
	if (n % 2 != 0) {
		n--;
	}
	return n;
}

int main(int argc, char **argv)
{
	uint16_t filtered[AUDIO_100HZ_LEN];
	uint16_t stereo[AUDIO_12000HZ_MONO_LEN * 2];
	uint16_t dump[8192];
	int dump_len = 0;
	size_t t;

	if (argc >= 2) {
		dump_len = load_dump(argv[1], dump, 8192);
	}

	for (t = 0; t < sizeof tones / sizeof tones[0]; t++) {
		const Tone *tone = &tones[t];
		const uint16_t *raw_wav = tone->data;
		const uint16_t *filt_wav;
		int raw_halfwords;
		int filt_halfwords;
		int raw_peak;
		int filt_peak;
		char path_raw[128];
		char path_filt[128];

		snprintf(path_raw, sizeof path_raw, "..\\audio_saida\\%s_sem_filtro.wav", tone->name);
		snprintf(path_filt, sizeof path_filt, "..\\audio_saida\\%s_com_filtro.wav", tone->name);

		if (tone->stereo) {
			applyFilterLowPass400HzStereo(tone->data, filtered, (uint16_t)tone->length);
			raw_wav = tone->data;
			filt_wav = filtered;
			raw_halfwords = tone->length;
			filt_halfwords = tone->length;
		} else {
			mono_to_stereo(tone->data, stereo, tone->length);
			write_wav(path_raw, stereo, tone->length * 2);
			applyFilterLowPass400HzMono(tone->data, filtered, (uint16_t)tone->length);
			mono_to_stereo(filtered, stereo, tone->length);
			raw_wav = NULL;
			filt_wav = stereo;
			raw_halfwords = 0;
			filt_halfwords = tone->length * 2;
		}

		if (dump_len > 0 && strcmp(tone->name, "6000hz") == 0) {
			filt_wav = dump;
			filt_halfwords = dump_len;
		}

		if (raw_wav != NULL) {
			write_wav(path_raw, raw_wav, raw_halfwords);
		}
		write_wav(path_filt, filt_wav, filt_halfwords);

		raw_peak = peak_abs(tone->data, tone->length, tone->stereo);
		filt_peak = peak_abs(filt_wav, filt_halfwords, 1);
		printf("%s: pico sem filtro %d, com filtro %d", tone->name, raw_peak, filt_peak);
		if (raw_peak > 0 && filt_peak > 0) {
			printf(", queda %.1f dB", 20.0 * log10((double)filt_peak / (double)raw_peak));
		}
		printf("\n");
	}
	return 0;
}
