#ifndef APPLICATION_USER_CORE_AUDIO_SYNTH_H_
#define APPLICATION_USER_CORE_AUDIO_SYNTH_H_

#include <stdint.h>

/* 6000 amostras a 48 kHz = 125 ms por semicolcheia (120 BPM); 128 passos = loop continuo de 16,0 s */
#define CHIPTUNE_STEP_SAMPLES 6000U
#define CHIPTUNE_SCORE_STEPS  128U

/* Estado continuo do sintetizador: acumuladores de fase de 32 bits, LFSR de 15 bits e contadores da partitura */
typedef struct {
	uint32_t bassPhase;
	uint32_t leadPhase;
	uint32_t arpPhase;
	uint16_t lfsr;
	uint16_t stepIndex;
	uint16_t sampleInStep;
} ChiptuneSynthState;

void chiptuneSynthReset(ChiptuneSynthState *state);
void chiptuneSynthFillStereo(ChiptuneSynthState *state, uint16_t *outStereo, uint16_t lengthHalfwords);

#endif
