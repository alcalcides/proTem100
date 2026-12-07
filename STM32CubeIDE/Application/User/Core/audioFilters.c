#include "audioFilters.h"
#include <stddef.h>

/*
 * TRICKY: passo de crossfade (1/256 por quadro = ~5,33 ms a 48 kHz).
 * Evita estalos/cliques audiveis ao alternar bypass <-> filtro ao vivo
 * durante a reproducao em streaming sem desligar o codec CS43L22.
 */
#define FILTER_CROSSFADE_STEP (1.0f / 256.0f)

/*
 * Coeficientes biquad Butterworth projetados por transformada bilinear com
 * pre-distorcao de frequencia (fs = 48000 Hz, Q = 1/sqrt(2)), armazenados como
 * literais float32 para rodar direto na FPU sem depender da libm em tempo real.
 */
static const BiquadCoeffs LPF_100HZ_SECTIONS[1] = {
	{4.24433681e-05f, 8.48867363e-05f, 4.24433681e-05f, -1.98148851f, 0.981658283f}
};

static const BiquadCoeffs HPF_1000HZ_SECTIONS[1] = {
	{9.11586668e-01f, -1.82317334e+00f, 9.11586668e-01f, -1.81534108e+00f, 8.31005589e-01f}
};

/*
 * TRICKY: BPF 300-3400 Hz implementado como cascata SOS (Second-Order Sections)
 * de um HPF de 2a ordem (300 Hz) seguido de um LPF de 2a ordem (3400 Hz).
 * Um polinomio direto de 4a ordem teria polos muito proximos do circulo unitario
 * em 48 kHz, perdendo precisao em float32 e podendo oscilar ou divergir.
 */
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

/**
 * @brief Processa uma amostra pela secao biquad em Forma Direta II Transposta (TDF-II).
 * @param c Ponteiro para os coeficientes normalizados da secao biquad.
 * @param state Ponteiro para o estado interno (atrasos z1 e z2) do canal.
 * @param x Amostra de entrada em ponto flutuante.
 * @retval Amostra filtrada em ponto flutuante.
 */
static float processBiquadSample(const BiquadCoeffs *c, BiquadState *state, float x) {
	/* TDF-II reduz erro de arredondamento em float32 com apenas 2 atrasos (z1, z2) */
	float y = c->b0 * x + state->z1;
	state->z1 = c->b1 * x - c->a1 * y + state->z2;
	state->z2 = c->b2 * x - c->a2 * y;
	return y;
}

/**
 * @brief Processa uma amostra por todas as secoes biquad em cascata (SOS) de um filtro.
 * @param spec Ponteiro para a especificacao do filtro ativo.
 * @param states Vetor de estados das secoes do canal em processamento.
 * @param x Amostra de entrada em ponto flutuante.
 * @retval Amostra resultante apos atravessar toda a cascata SOS.
 */
static float processCascadeSample(const AudioFilterSpec *spec, BiquadState *states, float x) {
	float y = x;
	for (uint8_t s = 0U; s < spec->numSections; s++) {
		y = processBiquadSample(&spec->sections[s], &states[s], y);
	}
	return y;
}

/**
 * @brief Converte uma amostra em ponto flutuante para PCM assinado de 16 bits com protecao contra NaN e saturacao.
 * @param sample Valor da amostra em ponto flutuante.
 * @retval Amostra PCM de 16 bits codificada em complemento de dois dentro de [-32768, 32767].
 */
static uint16_t floatToSignedPcm16(float sample) {
	/* TRICKY: !(sample == sample) detecta NaN IEEE-754 sem precisar de isnan() da libm */
	if (!(sample == sample)) {
		return 0U;
	}
	/* Arredondamento simetrico evita vies sistematico de truncamento antes do cast */
	float rounded = (sample >= 0.0f) ? (sample + 0.5f) : (sample - 0.5f);
	if (rounded > 32767.0f) {
		return (uint16_t)(int16_t)32767;
	}
	if (rounded < -32768.0f) {
		return (uint16_t)(int16_t)-32768;
	}
	return (uint16_t)(int16_t)rounded;
}

/**
 * @brief Zera os registradores de atraso (z1 e z2) de todas as secoes biquad de um canal.
 * @param states Vetor de estados com tamanho AUDIO_FILTER_MAX_SECTIONS.
 * @retval None
 */
static void resetBiquadStates(BiquadState *states) {
	for (uint8_t s = 0U; s < AUDIO_FILTER_MAX_SECTIONS; s++) {
		states[s].z1 = 0.0f;
		states[s].z2 = 0.0f;
	}
}

/**
 * @brief Consulta a especificacao de um filtro na tabela global filterList[] validando limites.
 * @param filterId Identificador do filtro desejado (0 = LPF 100 Hz, 1 = HPF 1 kHz, 2 = BPF 300-3400 Hz).
 * @retval Ponteiro para a especificacao na Flash, ou NULL se o indice ou numero de secoes for invalido.
 */
const AudioFilterSpec *audioFilterGetSpec(AudioFilterId filterId) {
	/* TRICKY: cast para uint32_t captura indices negativos e valores acima de FILTER_COUNT em uma unica comparacao */
	uint32_t idx = (uint32_t)filterId;
	if (idx >= (uint32_t)FILTER_COUNT) {
		return NULL;
	}
	if (filterList[idx].numSections > AUDIO_FILTER_MAX_SECTIONS) {
		return NULL;
	}
	return &filterList[idx];
}

/**
 * @brief Inicializa ou reinicia o estado de streaming continuo de um filtro antes de iniciar o DMA.
 * @param streamState Ponteiro para a estrutura de estado de streaming (canais L/R e fator wetMix).
 * @param filterId Identificador do filtro configurado em FILTER_INDEX.
 * @param initialEnabled Estado inicial: 0 para comecar em bypass (wetMix = 0.0); diferente de 0 para iniciar filtrado (wetMix = 1.0).
 * @retval None
 */
void audioFilterStreamReset(AudioFilterStreamState *streamState, AudioFilterId filterId, uint8_t initialEnabled) {
	if (streamState == NULL) {
		return;
	}
	streamState->filterId = filterId;
	streamState->wetMix = (initialEnabled != 0U) ? 1.0f : 0.0f;
	resetBiquadStates(streamState->left);
	resetBiquadStates(streamState->right);
}

/**
 * @brief Processa um bloco estereo em streaming continuo com estado biquad preservado e crossfade sem estalos.
 * @param streamState Ponteiro para o estado continuo mantido entre blocos do DMA.
 * @param inStereo Ponteiro para as amostras estereo L/R intercaladas de entrada.
 * @param outStereo Ponteiro para o buffer de saida (pode coincidir com inStereo para operacao in-place).
 * @param lengthHalfwords Quantidade total de meias-palavras (uint16_t) do bloco.
 * @param filterEnabled Estado desejado no bloco atual: 0 para bypass; diferente de 0 para filtro ativo.
 * @retval None
 */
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

	/* Garante numero par de meias-palavras para processar apenas pares completos (L, R) */
	usableHalfwords = ((uint32_t)lengthHalfwords / 2U) * 2U;
	targetMix = (filterEnabled != 0U) ? 1.0f : 0.0f;

	for (uint32_t i = 0U; i < usableHalfwords; i += 2U) {
		/* Le rawL/rawR antes de gravar em outStereo, permitindo aliasing seguro quando inStereo == outStereo */
		uint16_t rawL = inStereo[i];
		uint16_t rawR = inStereo[i + 1U];
		float xL = (float)(int16_t)rawL;
		float xR = (float)(int16_t)rawR;
		/*
		 * TRICKY: os biquads avancam em TODAS as amostras mesmo em bypass (wetMix = 0).
		 * Assim os registradores z1/z2 ja chegam sincronizados com a musica quando o usuario
		 * aciona B1, evitando salto transiente ou estalo de fase na ativacao.
		 */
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

		/* No bypass puro devolve os bytes originais exatos; na rampa interpola dry <-> wet */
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

/**
 * @brief Aplica um filtro da tabela filterList[] sobre um ciclo estereo L/R intercalado com aquecimento previo.
 * @param filterId Identificador do filtro desejado na tabela filterList[].
 * @param inStereo Ponteiro para o vetor de entrada estereo na Flash.
 * @param outStereo Ponteiro para o buffer de saida estereo na SRAM (suporta operacao in-place).
 * @param lengthHalfwords Quantidade total de meias-palavras (uint16_t) do ciclo estereo.
 * @retval None
 */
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
	/* TRICKY: divisao teto em uint32_t evita overflow de 16 bits quando lengthHalfwords for proximo de 65535 */
	warmupCycles = (spec->settleFrames + frames - 1U) / frames;

	/*
	 * TRICKY: aquece ciclos inteiros do tom sem gravar a saida ate atingir regime permanente.
	 * Sem isso, o inicio do ciclo (z1 = z2 = 0) nao casa com o final filtrado e a emenda circular
	 * do DMA gera um degrau artificial cheio de harmonicos espurios na placa e na FFT.
	 */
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

/**
 * @brief Aplica um filtro da tabela filterList[] sobre um ciclo mono com aquecimento previo.
 * @param filterId Identificador do filtro desejado na tabela filterList[].
 * @param inMono Ponteiro para o vetor de entrada mono na Flash.
 * @param outMono Ponteiro para o buffer de saida mono na SRAM (suporta operacao in-place).
 * @param length Quantidade de amostras do ciclo mono.
 * @retval None
 */
void applyAudioFilterMono(AudioFilterId filterId, const uint16_t *inMono, uint16_t *outMono, uint16_t length) {
	const AudioFilterSpec *spec = audioFilterGetSpec(filterId);
	BiquadState state[AUDIO_FILTER_MAX_SECTIONS];
	uint32_t warmupCycles;

	if ((spec == NULL) || (inMono == NULL) || (outMono == NULL) || (length == 0U)) {
		return;
	}

	resetBiquadStates(state);
	/* TRICKY: divisao teto em uint32_t evita overflow de 16 bits em vetores grandes (ex.: length = 64000) */
	warmupCycles = (spec->settleFrames + (uint32_t)length - 1U) / (uint32_t)length;

	/* Aquecimento previo em ciclos completos para garantir continuidade entre fim e inicio do buffer circular */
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

/**
 * @brief Aplica o filtro passa-baixas Butterworth de 2a ordem (100 Hz @ 48 kHz) sobre um ciclo estereo L/R intercalado.
 * @param inStereo Ponteiro para o vetor de entrada estereo na Flash.
 * @param outStereo Ponteiro para o buffer de saida estereo na SRAM.
 * @param lengthHalfwords Quantidade total de meias-palavras (uint16_t) do ciclo estereo.
 * @retval None
 */
void applyFilterButterworthLowPass100HzStereo(const uint16_t *inStereo, uint16_t *outStereo, uint16_t lengthHalfwords) {
	applyAudioFilterStereo(AUDIO_FILTER_LPF_100HZ, inStereo, outStereo, lengthHalfwords);
}

/**
 * @brief Aplica o filtro passa-baixas Butterworth de 2a ordem (100 Hz @ 48 kHz) sobre um ciclo mono com aquecimento previo.
 * @param inMono Ponteiro para o vetor de entrada mono na Flash.
 * @param outMono Ponteiro para o buffer de saida mono na SRAM.
 * @param length Quantidade de amostras do ciclo mono.
 * @retval None
 */
void applyFilterButterworthLowPass100HzMono(const uint16_t *inMono, uint16_t *outMono, uint16_t length) {
	applyAudioFilterMono(AUDIO_FILTER_LPF_100HZ, inMono, outMono, length);
}
