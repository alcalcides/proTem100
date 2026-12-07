#include "audioSynth.h"
#include <stddef.h>

enum {
	NOTE_REST = 0U,
	NOTE_GS1,
	NOTE_A1,
	NOTE_B1,
	NOTE_C2,
	NOTE_D2,
	NOTE_E2,
	NOTE_F2,
	NOTE_G2,
	NOTE_GS3,
	NOTE_A3,
	NOTE_B3,
	NOTE_C4,
	NOTE_D4,
	NOTE_DS4,
	NOTE_E4,
	NOTE_F4,
	NOTE_G4,
	NOTE_GS4,
	NOTE_A4,
	NOTE_B4,
	NOTE_C5,
	NOTE_D5,
	NOTE_DS5,
	NOTE_E5,
	NOTE_F5,
	NOTE_FS5,
	NOTE_G5,
	NOTE_GS5,
	NOTE_A5,
	NOTE_B5,
	NOTE_C6,
	NOTE_D6,
	NOTE_E6,
	NOTE_COUNT
};

enum {
	PERC_NONE = 0U,
	PERC_HH = 1U,
	PERC_SNARE = 2U
};

/* Precomputed 32-bit NCO phase increments: round(f * 2^32 / 48000 Hz) avoids runtime libm dependency */
static const uint32_t NOTE_PHASE_INC[NOTE_COUNT] = {
	0U,         /* REST */
	4645104U,   /* G#1  51.913 Hz */
	4921317U,   /* A1   55.000 Hz */
	5523991U,   /* B1   61.735 Hz */
	5852465U,   /* C2   65.406 Hz */
	6569170U,   /* D2   73.416 Hz */
	7373644U,   /* E2   82.407 Hz */
	7812103U,   /* F2   87.307 Hz */
	8768789U,   /* G2   97.999 Hz */
	18580418U,  /* G#3 207.652 Hz */
	19685267U,  /* A3  220.000 Hz */
	22095965U,  /* B3  246.942 Hz */
	23409859U,  /* C4  261.626 Hz */
	26276679U,  /* D4  293.665 Hz */
	27839171U,  /* D#4 311.127 Hz */
	29494575U,  /* E4  329.628 Hz */
	31248413U,  /* F4  349.228 Hz */
	35075158U,  /* G4  391.995 Hz */
	37160835U,  /* G#4 415.305 Hz */
	39370534U,  /* A4  440.000 Hz */
	44191930U,  /* B4  493.883 Hz */
	46819719U,  /* C5  523.251 Hz */
	52553357U,  /* D5  587.330 Hz */
	55678342U,  /* D#5 622.254 Hz */
	58989149U,  /* E5  659.255 Hz */
	62496826U,  /* F5  698.456 Hz */
	66213081U,  /* F#5 739.989 Hz */
	70150316U,  /* G5  783.991 Hz */
	74321671U,  /* G#5 830.609 Hz */
	78741067U,  /* A5  880.000 Hz */
	88383859U,  /* B5  987.767 Hz */
	93639437U,  /* C6 1046.502 Hz */
	105106715U, /* D6 1174.659 Hz */
	117978298U  /* E6 1318.510 Hz */
};

typedef struct {
	uint8_t bass;
	uint8_t lead;
	uint8_t arp;
	uint8_t perc;
} ChiptuneStep;

/* Public-domain arrangement (Mozart K. 331): bass kept < 100 Hz while lead/arp/noise populate 207-1319+ Hz */
static const ChiptuneStep CHIPTUNE_SCORE[CHIPTUNE_SCORE_STEPS] = {
	/* Phrase 1 (steps 0..31) */
	{NOTE_E2,  NOTE_B4,   NOTE_E4,   PERC_NONE},
	{NOTE_E2,  NOTE_A4,   NOTE_REST, PERC_HH},
	{NOTE_A1,  NOTE_GS4,  NOTE_C4,   PERC_SNARE},
	{NOTE_A1,  NOTE_A4,   NOTE_E4,   PERC_HH},
	{NOTE_A1,  NOTE_C5,   NOTE_A3,   PERC_NONE},
	{NOTE_A1,  NOTE_C5,   NOTE_C4,   PERC_HH},
	{NOTE_E2,  NOTE_REST, NOTE_E4,   PERC_SNARE},
	{NOTE_E2,  NOTE_REST, NOTE_C4,   PERC_HH},
	{NOTE_A1,  NOTE_D5,   NOTE_E4,   PERC_NONE},
	{NOTE_A1,  NOTE_C5,   NOTE_REST, PERC_HH},
	{NOTE_E2,  NOTE_B4,   NOTE_C4,   PERC_SNARE},
	{NOTE_E2,  NOTE_C5,   NOTE_E4,   PERC_HH},
	{NOTE_A1,  NOTE_E5,   NOTE_A3,   PERC_NONE},
	{NOTE_A1,  NOTE_E5,   NOTE_C4,   PERC_HH},
	{NOTE_E2,  NOTE_REST, NOTE_E4,   PERC_SNARE},
	{NOTE_E2,  NOTE_REST, NOTE_C4,   PERC_HH},
	{NOTE_D2,  NOTE_F5,   NOTE_F4,   PERC_NONE},
	{NOTE_D2,  NOTE_E5,   NOTE_D4,   PERC_HH},
	{NOTE_E2,  NOTE_DS5,  NOTE_B3,   PERC_SNARE},
	{NOTE_E2,  NOTE_E5,   NOTE_GS3,  PERC_HH},
	{NOTE_A1,  NOTE_B5,   NOTE_C4,   PERC_NONE},
	{NOTE_A1,  NOTE_A5,   NOTE_E4,   PERC_HH},
	{NOTE_E2,  NOTE_GS5,  NOTE_A4,   PERC_SNARE},
	{NOTE_E2,  NOTE_A5,   NOTE_E4,   PERC_HH},
	{NOTE_A1,  NOTE_B5,   NOTE_C4,   PERC_NONE},
	{NOTE_A1,  NOTE_A5,   NOTE_E4,   PERC_HH},
	{NOTE_E2,  NOTE_GS5,  NOTE_A4,   PERC_SNARE},
	{NOTE_E2,  NOTE_A5,   NOTE_E4,   PERC_HH},
	{NOTE_A1,  NOTE_C6,   NOTE_E4,   PERC_NONE},
	{NOTE_A1,  NOTE_C6,   NOTE_C4,   PERC_HH},
	{NOTE_C2,  NOTE_A5,   NOTE_E4,   PERC_SNARE},
	{NOTE_C2,  NOTE_C6,   NOTE_A4,   PERC_HH},

	/* Phrase 2 (steps 32..63) */
	{NOTE_E2,  NOTE_B5,   NOTE_G4,   PERC_NONE},
	{NOTE_E2,  NOTE_A5,   NOTE_E4,   PERC_HH},
	{NOTE_G2,  NOTE_G5,   NOTE_B3,   PERC_SNARE},
	{NOTE_G2,  NOTE_A5,   NOTE_E4,   PERC_HH},
	{NOTE_E2,  NOTE_B5,   NOTE_G4,   PERC_NONE},
	{NOTE_E2,  NOTE_A5,   NOTE_E4,   PERC_HH},
	{NOTE_B1,  NOTE_G5,   NOTE_B3,   PERC_SNARE},
	{NOTE_B1,  NOTE_A5,   NOTE_E4,   PERC_HH},
	{NOTE_E2,  NOTE_B5,   NOTE_G4,   PERC_NONE},
	{NOTE_E2,  NOTE_A5,   NOTE_E4,   PERC_HH},
	{NOTE_B1,  NOTE_G5,   NOTE_DS4,  PERC_SNARE},
	{NOTE_B1,  NOTE_FS5,  NOTE_B3,   PERC_HH},
	{NOTE_E2,  NOTE_E5,   NOTE_G4,   PERC_NONE},
	{NOTE_E2,  NOTE_E5,   NOTE_E4,   PERC_HH},
	{NOTE_E2,  NOTE_G5,   NOTE_B3,   PERC_SNARE},
	{NOTE_E2,  NOTE_E5,   NOTE_E4,   PERC_HH},
	{NOTE_D2,  NOTE_F5,   NOTE_A4,   PERC_NONE},
	{NOTE_D2,  NOTE_E5,   NOTE_F4,   PERC_HH},
	{NOTE_F2,  NOTE_D5,   NOTE_D4,   PERC_SNARE},
	{NOTE_F2,  NOTE_C5,   NOTE_A3,   PERC_HH},
	{NOTE_E2,  NOTE_B4,   NOTE_GS4,  PERC_NONE},
	{NOTE_E2,  NOTE_A4,   NOTE_E4,   PERC_HH},
	{NOTE_GS1, NOTE_GS4,  NOTE_B3,   PERC_SNARE},
	{NOTE_GS1, NOTE_A4,   NOTE_E4,   PERC_HH},
	{NOTE_A1,  NOTE_C5,   NOTE_A4,   PERC_NONE},
	{NOTE_A1,  NOTE_B4,   NOTE_E4,   PERC_HH},
	{NOTE_E2,  NOTE_A4,   NOTE_C4,   PERC_SNARE},
	{NOTE_E2,  NOTE_GS4,  NOTE_B3,   PERC_HH},
	{NOTE_A1,  NOTE_A4,   NOTE_C4,   PERC_NONE},
	{NOTE_A1,  NOTE_A4,   NOTE_E4,   PERC_HH},
	{NOTE_E2,  NOTE_REST, NOTE_A4,   PERC_SNARE},
	{NOTE_E2,  NOTE_REST, NOTE_E4,   PERC_HH},

	/* Phrase 3 (steps 64..95) */
	{NOTE_C2,  NOTE_C5,   NOTE_E4,   PERC_NONE},
	{NOTE_C2,  NOTE_D5,   NOTE_G4,   PERC_HH},
	{NOTE_G2,  NOTE_E5,   NOTE_C5,   PERC_SNARE},
	{NOTE_G2,  NOTE_E5,   NOTE_G4,   PERC_HH},
	{NOTE_C2,  NOTE_E5,   NOTE_E4,   PERC_NONE},
	{NOTE_C2,  NOTE_F5,   NOTE_G4,   PERC_HH},
	{NOTE_G2,  NOTE_E5,   NOTE_C5,   PERC_SNARE},
	{NOTE_G2,  NOTE_D5,   NOTE_G4,   PERC_HH},
	{NOTE_A1,  NOTE_C5,   NOTE_E4,   PERC_NONE},
	{NOTE_A1,  NOTE_B4,   NOTE_C4,   PERC_HH},
	{NOTE_E2,  NOTE_A4,   NOTE_A3,   PERC_SNARE},
	{NOTE_E2,  NOTE_B4,   NOTE_C4,   PERC_HH},
	{NOTE_C2,  NOTE_C5,   NOTE_E4,   PERC_NONE},
	{NOTE_C2,  NOTE_D5,   NOTE_G4,   PERC_HH},
	{NOTE_G2,  NOTE_E5,   NOTE_C5,   PERC_SNARE},
	{NOTE_G2,  NOTE_C5,   NOTE_G4,   PERC_HH},
	{NOTE_D2,  NOTE_D5,   NOTE_F4,   PERC_NONE},
	{NOTE_D2,  NOTE_E5,   NOTE_A4,   PERC_HH},
	{NOTE_A1,  NOTE_F5,   NOTE_D4,   PERC_SNARE},
	{NOTE_A1,  NOTE_F5,   NOTE_A4,   PERC_HH},
	{NOTE_D2,  NOTE_F5,   NOTE_F4,   PERC_NONE},
	{NOTE_D2,  NOTE_G5,   NOTE_A4,   PERC_HH},
	{NOTE_A1,  NOTE_F5,   NOTE_D4,   PERC_SNARE},
	{NOTE_A1,  NOTE_E5,   NOTE_A4,   PERC_HH},
	{NOTE_G2,  NOTE_D5,   NOTE_G4,   PERC_NONE},
	{NOTE_G2,  NOTE_C5,   NOTE_B4,   PERC_HH},
	{NOTE_D2,  NOTE_B4,   NOTE_D4,   PERC_SNARE},
	{NOTE_D2,  NOTE_A4,   NOTE_G4,   PERC_HH},
	{NOTE_G2,  NOTE_G4,   NOTE_B3,   PERC_NONE},
	{NOTE_G2,  NOTE_G4,   NOTE_D4,   PERC_HH},
	{NOTE_G2,  NOTE_A4,   NOTE_G4,   PERC_SNARE},
	{NOTE_G2,  NOTE_B4,   NOTE_D4,   PERC_HH},

	/* Phrase 4 (steps 96..127) */
	{NOTE_C2,  NOTE_C6,   NOTE_E4,   PERC_NONE},
	{NOTE_C2,  NOTE_B5,   NOTE_G4,   PERC_HH},
	{NOTE_G2,  NOTE_A5,   NOTE_C5,   PERC_SNARE},
	{NOTE_G2,  NOTE_G5,   NOTE_G4,   PERC_HH},
	{NOTE_F2,  NOTE_F5,   NOTE_A4,   PERC_NONE},
	{NOTE_F2,  NOTE_E5,   NOTE_F4,   PERC_HH},
	{NOTE_C2,  NOTE_D5,   NOTE_C4,   PERC_SNARE},
	{NOTE_C2,  NOTE_C5,   NOTE_F4,   PERC_HH},
	{NOTE_D2,  NOTE_D5,   NOTE_F4,   PERC_NONE},
	{NOTE_D2,  NOTE_F5,   NOTE_A4,   PERC_HH},
	{NOTE_A1,  NOTE_A5,   NOTE_D4,   PERC_SNARE},
	{NOTE_A1,  NOTE_F5,   NOTE_A4,   PERC_HH},
	{NOTE_E2,  NOTE_E5,   NOTE_GS4,  PERC_NONE},
	{NOTE_E2,  NOTE_GS5,  NOTE_B4,   PERC_HH},
	{NOTE_GS1, NOTE_B5,   NOTE_E4,   PERC_SNARE},
	{NOTE_GS1, NOTE_GS5,  NOTE_B4,   PERC_HH},
	{NOTE_A1,  NOTE_A5,   NOTE_E4,   PERC_NONE},
	{NOTE_A1,  NOTE_C6,   NOTE_A4,   PERC_HH},
	{NOTE_E2,  NOTE_E6,   NOTE_C5,   PERC_SNARE},
	{NOTE_E2,  NOTE_C6,   NOTE_A4,   PERC_HH},
	{NOTE_E2,  NOTE_B5,   NOTE_GS4,  PERC_NONE},
	{NOTE_E2,  NOTE_A5,   NOTE_E4,   PERC_HH},
	{NOTE_GS1, NOTE_GS5,  NOTE_B3,   PERC_SNARE},
	{NOTE_GS1, NOTE_B5,   NOTE_E4,   PERC_HH},
	{NOTE_A1,  NOTE_A5,   NOTE_C4,   PERC_NONE},
	{NOTE_A1,  NOTE_A5,   NOTE_E4,   PERC_HH},
	{NOTE_E2,  NOTE_E5,   NOTE_A4,   PERC_SNARE},
	{NOTE_E2,  NOTE_C5,   NOTE_E4,   PERC_HH},
	{NOTE_A1,  NOTE_A4,   NOTE_C4,   PERC_NONE},
	{NOTE_A1,  NOTE_REST, NOTE_E4,   PERC_HH},
	{NOTE_E2,  NOTE_REST, NOTE_A4,   PERC_SNARE},
	{NOTE_E2,  NOTE_REST, NOTE_E4,   PERC_HH}
};

static uint16_t synthFloatToSignedPcm16(float sample) {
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

static uint16_t advanceLfsr(uint16_t lfsr) {
	uint16_t bit = lfsr & 1U;
	/* 15-bit Galois LFSR (x^15 + x^14 + 1 -> mask 0x6000) for white-like chiptune noise */
	return (uint16_t)((lfsr >> 1U) ^ (bit ? 0x6000U : 0U));
}

void chiptuneSynthReset(ChiptuneSynthState *state) {
	if (state == NULL) {
		return;
	}
	state->bassPhase = 0U;
	state->leadPhase = 0U;
	state->arpPhase = 0U;
	state->lfsr = 0x7FFFU;
	state->stepIndex = 0U;
	state->sampleInStep = 0U;
}

void chiptuneSynthFillStereo(ChiptuneSynthState *state, uint16_t *outStereo, uint16_t lengthHalfwords) {
	uint32_t usableHalfwords;
	uint16_t stepIdx;
	uint16_t k;

	if ((state == NULL) || (outStereo == NULL) || (lengthHalfwords < 2U)) {
		return;
	}

	stepIdx = (state->stepIndex < CHIPTUNE_SCORE_STEPS) ? state->stepIndex : 0U;
	k = (state->sampleInStep < CHIPTUNE_STEP_SAMPLES) ? state->sampleInStep : 0U;
	if (state->lfsr == 0U) {
		state->lfsr = 0x7FFFU;
	}

	usableHalfwords = ((uint32_t)lengthHalfwords / 2U) * 2U;

	for (uint32_t i = 0U; i < usableHalfwords; i += 2U) {
		const ChiptuneStep *step = &CHIPTUNE_SCORE[stepIdx];
		uint32_t incBass = NOTE_PHASE_INC[step->bass];
		uint32_t incLead = NOTE_PHASE_INC[step->lead];
		uint32_t incArp = NOTE_PHASE_INC[step->arp];
		float e1;
		float e2;
		float e3;
		float e4;
		float w1;
		float w2;
		float w3;
		float w4;
		float mix;
		uint16_t sample;

		if (incBass == 0U) {
			e1 = 0.0f;
		} else if (k < 128U) {
			e1 = (float)k * (1.0f / 128.0f);
		} else if (k > 5200U) {
			e1 = (float)(CHIPTUNE_STEP_SAMPLES - k) * (1.0f / 800.0f);
		} else {
			e1 = 1.0f;
		}

		if (incLead == 0U) {
			e2 = 0.0f;
		} else if (k < 64U) {
			e2 = (float)k * (1.0f / 64.0f);
		} else {
			e2 = 1.0f - (float)(k - 64U) * (1.0f / 8000.0f);
			if (e2 < 0.35f) {
				e2 = 0.35f;
			}
		}

		if (incArp == 0U) {
			e3 = 0.0f;
		} else if (k < 48U) {
			e3 = (float)k * (1.0f / 48.0f);
		} else if (k < 4048U) {
			e3 = 1.0f - (float)(k - 48U) * (1.0f / 4000.0f);
		} else {
			e3 = 0.0f;
		}

		if ((step->perc == PERC_SNARE) && (k < 2400U)) {
			e4 = (float)(2400U - k) * (1.0f / 2400.0f);
			if ((k % 6U) == 0U) {
				state->lfsr = advanceLfsr(state->lfsr);
			}
		} else if ((step->perc == PERC_HH) && (k < 1000U)) {
			e4 = (float)(1000U - k) * (1.0f / 1000.0f);
			if ((k % 2U) == 0U) {
				state->lfsr = advanceLfsr(state->lfsr);
			}
		} else {
			e4 = 0.0f;
		}

		state->bassPhase += incBass;
		state->leadPhase += incLead;
		state->arpPhase += incArp;

		{
			uint32_t t16 = state->bassPhase >> 16U;
			w1 = (t16 < 32768U) ? (-1.0f + (float)t16 * (2.0f / 32768.0f))
			                    : (3.0f - (float)t16 * (2.0f / 32768.0f));
		}
		/* Zero-DC 25% pulse (+1.35 / -0.45 -> DC mean = 0.25*1.35 + 0.75*(-0.45) = 0) */
		w2 = (state->leadPhase < 0x40000000U) ? 1.35f : -0.45f;
		w3 = (state->arpPhase < 0x80000000U) ? 1.0f : -1.0f;
		w4 = (state->lfsr & 1U) ? 1.0f : -1.0f;

		mix = (0.38f * w1 * e1 + 0.30f * w2 * e2 + 0.14f * w3 * e3 + 0.14f * w4 * e4) * 26000.0f;
		sample = synthFloatToSignedPcm16(mix);

		outStereo[i] = sample;
		outStereo[i + 1U] = sample;

		k++;
		if (k >= CHIPTUNE_STEP_SAMPLES) {
			k = 0U;
			stepIdx++;
			if (stepIdx >= CHIPTUNE_SCORE_STEPS) {
				stepIdx = 0U;
			}
		}
	}

	state->stepIndex = stepIdx;
	state->sampleInStep = k;
}
