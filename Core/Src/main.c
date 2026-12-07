/* USER CODE BEGIN Header */
/**
 ******************************************************************************
 * @file           : main.c
 * @brief          : Main program body
 ******************************************************************************
 * @attention
 *
 * Copyright (c) 2026 STMicroelectronics.
 * All rights reserved.
 *
 * This software is licensed under terms that can be found in the LICENSE file
 * in the root directory of this software component.
 * If no LICENSE file comes with this software, it is provided AS-IS.
 *
 ******************************************************************************
 */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "audio_signals.h"
#include "CS43L22.h"
#include "userErrorsHandler.h"
#include "audioFilters.h"
#include "audioSynth.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2C_HandleTypeDef hi2c1;
I2S_HandleTypeDef hi2s3;
DMA_HandleTypeDef hdma_spi3_tx;

TIM_HandleTypeDef htim7;

/* USER CODE BEGIN PV */
#define BUFFER_LENGTH        AUDIO_MAX_STEREO_LEN
/* PLAYLIST_INDEX: 0..14 = senoides de 1 ciclo em Flash; 15 = musica Chiptune8Bit em tempo real */
#define PLAYLIST_INDEX       0
/* FILTER_INDEX: 0 = LPF 100 Hz, 1 = HPF 1000 Hz, 2 = BPF 300-3400 Hz */
#define FILTER_INDEX         AUDIO_FILTER_LPF_100HZ
#define INITIAL_FILTER_STATE 0U

uint16_t audioBuffer[BUFFER_LENGTH] __attribute__((aligned(4)));
volatile uint16_t activeAudioLength = 0U;
volatile uint8_t isFilterEnabled = 0U;
volatile uint8_t activeFilterIndex = 0U;
static uint8_t isCodecPoweredUp = 0U;
static uint8_t isStreamingTrack = 0U;
static ChiptuneSynthState chiptuneSynthState;
static AudioFilterStreamState streamFilterState;
/*
 * TRICKY: duas flags volatile uint8_t separadas (em vez de um bitmask compartilhado) evitam
 * condicao de corrida read-modify-write entre a interrupcao do DMA e o laco while(1).
 */
static volatile uint8_t streamFirstHalfPending = 0U;
static volatile uint8_t streamSecondHalfPending = 0U;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_I2C1_Init(void);
static void MX_I2S3_Init(void);
static void MX_TIM7_Init(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/**
 * @brief Copia amostras PCM de 16 bits da memoria Flash para a SRAM em modo bypass.
 * @param in Ponteiro para o vetor de entrada na Flash.
 * @param out Ponteiro para o buffer de destino na SRAM.
 * @param length Quantidade de meias-palavras (uint16_t) a copiar.
 * @retval None
 */
static void copyAudioToRam(const uint16_t *in, uint16_t *out, uint16_t length) {
	for (uint32_t i = 0U; i < (uint32_t)length; i++) {
		out[i] = in[i];
	}
}

/**
 * @brief Expande in-place um vetor mono para quadros estereo L/R intercalados no padrao I2S Philips.
 * @param buffer Ponteiro para o buffer contendo as amostras mono na primeira metade.
 * @param monoLength Quantidade de amostras mono de entrada (a saida ocupa 2 * monoLength meias-palavras).
 * @retval None
 */
static void expandMonoToStereoInPlace(uint16_t *buffer, uint16_t monoLength) {
	for (uint16_t i = monoLength; i > 0U; i--) {
		uint16_t sample = buffer[i - 1U];
		uint16_t stereoIndex = (uint16_t)((i - 1U) * 2U);
		buffer[stereoIndex] = sample;
		buffer[stereoIndex + 1U] = sample;
	}
}

/**
 * @brief Sincroniza o LED vermelho (LD5) com o estado atual do filtro digital.
 * @param enabled Estado do filtro: 0 para bypass (LED apagado) ou diferente de 0 para filtro ativo (LED aceso).
 * @retval None
 */
static void syncFilterLed(uint8_t enabled) {
	HAL_GPIO_WritePin(LD5_GPIO_Port, LD5_Pin, enabled ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

/**
 * @brief Prepara o buffer na SRAM com desligamento seguro do codec, parada do DMA, filtragem ou bypass, barreira __DSB e retomada da saida I2S.
 * @param codecAddr Endereco I2C do codec CS43L22 no formato HAL (0x94 ou 0x96).
 * @param filterId Seleciona o filtro ativo na tabela filterList[] quando isWithFilter != 0.
 * @param isWithFilter Seleciona o processamento: diferente de 0 aplica o filtro; 0 copia sem filtro.
 * @param audioData Ponteiro para o vetor PCM constante na Flash.
 * @param length Quantidade de meias-palavras (uint16_t) da faixa de entrada.
 * @param isStereo Indica o formato da faixa de entrada: 1 para estereo L/R ou 0 para mono (expandido para L/R).
 * @retval None
 */
static void playAudio(uint16_t codecAddr, AudioFilterId filterId, uint8_t isWithFilter, const uint16_t *audioData, uint16_t length, uint8_t isStereo) {
	uint16_t dmaLength;

	if (codecAddr == 0U) {
		userErrorHandler(2);
	}

	if (audioFilterGetSpec(filterId) == NULL) {
		userErrorHandler(6);
	}

	if ((audioData == NULL) || (length == 0U)
			|| (!isStereo && (length > (BUFFER_LENGTH / 2U)))
			|| (isStereo && ((length > BUFFER_LENGTH) || ((length % 2U) != 0U)))) {
		userErrorHandler(3);
	}

	dmaLength = isStereo ? length : (uint16_t)(length * 2U);

	if (isCodecPoweredUp != 0U) {
		if (CS43L22_SafePowerDown(codecAddr) != HAL_OK) {
			userErrorHandler(2);
		}
		isCodecPoweredUp = 0U;
	}

	if ((hi2s3.State != HAL_I2S_STATE_READY) || (hdma_spi3_tx.State != HAL_DMA_STATE_READY)) {
		if (HAL_I2S_DMAStop(&hi2s3) != HAL_OK) {
			userErrorHandler(4);
		}
	}

	if (isWithFilter && isStereo) {
		applyAudioFilterStereo(filterId, audioData, audioBuffer, length);
	} else if (isWithFilter && !isStereo) {
		applyAudioFilterMono(filterId, audioData, audioBuffer, length);
		expandMonoToStereoInPlace(audioBuffer, length);
	} else if (isStereo) {
		copyAudioToRam(audioData, audioBuffer, length);
	} else {
		copyAudioToRam(audioData, audioBuffer, length);
		expandMonoToStereoInPlace(audioBuffer, length);
	}

	activeAudioLength = dmaLength;
	__DSB();

	if (HAL_I2S_Transmit_DMA(&hi2s3, audioBuffer, dmaLength) != HAL_OK) {
		userErrorHandler(5);
	}

	HAL_Delay(5U);
	if (CS43L22_ResumeOutput(codecAddr) != HAL_OK) {
		userErrorHandler(2);
	}
	isCodecPoweredUp = 1U;
}

/**
 * @brief Sintetiza e filtra in-place uma metade inativa do buffer circular ping-pong.
 * @param halfBuffer Ponteiro para o inicio da metade do buffer SRAM (1a ou 2a metade).
 * @param halfLengthHalfwords Quantidade de meias-palavras (uint16_t) da metade a renderizar.
 * @retval None
 */
static void renderStreamHalf(uint16_t *halfBuffer, uint16_t halfLengthHalfwords) {
	/* A sintese grava direto na metade livre do DMA e o filtro processa in-place com crossfade */
	chiptuneSynthFillStereo(&chiptuneSynthState, halfBuffer, halfLengthHalfwords);
	audioFilterStreamProcessStereo(&streamFilterState, halfBuffer, halfBuffer, halfLengthHalfwords, isFilterEnabled);
}

/**
 * @brief Inicia o streaming DMA ping-pong da faixa musical apos configurar codec, estado do filtro e duas metades iniciais.
 * @param codecAddr Endereco I2C do codec CS43L22 no formato HAL (0x94 ou 0x96).
 * @param filterId Filtro selecionado em FILTER_INDEX para a alternancia ao vivo via B1.
 * @param isWithFilter Estado inicial do filtro (0 = bypass; diferente de 0 = filtro ativo).
 * @retval None
 */
static void startStreamingAudio(uint16_t codecAddr, AudioFilterId filterId, uint8_t isWithFilter) {
	if (codecAddr == 0U) {
		userErrorHandler(2);
	}
	if (audioFilterGetSpec(filterId) == NULL) {
		userErrorHandler(6);
	}

	if (isCodecPoweredUp != 0U) {
		if (CS43L22_SafePowerDown(codecAddr) != HAL_OK) {
			userErrorHandler(2);
		}
		isCodecPoweredUp = 0U;
	}

	if ((hi2s3.State != HAL_I2S_STATE_READY) || (hdma_spi3_tx.State != HAL_DMA_STATE_READY)) {
		if (HAL_I2S_DMAStop(&hi2s3) != HAL_OK) {
			userErrorHandler(4);
		}
	}

	chiptuneSynthReset(&chiptuneSynthState);
	audioFilterStreamReset(&streamFilterState, filterId, isWithFilter);
	streamFirstHalfPending = 0U;
	streamSecondHalfPending = 0U;

	/*
	 * TRICKY: preenche as duas metades de 1200 meias-palavras (12,5 ms cada) ANTES de ligar
	 * o DMA circular e executa barreira de memoria antes da transmissao I2S.
	 */
	renderStreamHalf(&audioBuffer[0], AUDIO_STREAM_HALF_LEN);
	renderStreamHalf(&audioBuffer[AUDIO_STREAM_HALF_LEN], AUDIO_STREAM_HALF_LEN);

	activeAudioLength = AUDIO_STREAM_BUFFER_LEN;
	__DSB();

	if (HAL_I2S_Transmit_DMA(&hi2s3, audioBuffer, AUDIO_STREAM_BUFFER_LEN) != HAL_OK) {
		userErrorHandler(5);
	}

	HAL_Delay(5U);
	if (CS43L22_ResumeOutput(codecAddr) != HAL_OK) {
		userErrorHandler(2);
	}
	isCodecPoweredUp = 1U;
}

/* USER CODE END 0 */

/**
 * @brief  The application entry point.
 * @retval int
 */
int main(void) {

	/* USER CODE BEGIN 1 */

	/* USER CODE END 1 */

	/* MCU Configuration--------------------------------------------------------*/

	/* Reset of all peripherals, Initializes the Flash interface and the Systick. */
	HAL_Init();

	/* USER CODE BEGIN Init */

	/* USER CODE END Init */

	/* Configure the system clock */
	SystemClock_Config();

	/* USER CODE BEGIN SysInit */

	/* USER CODE END SysInit */

	/* Initialize all configured peripherals */
	MX_GPIO_Init();
	MX_DMA_Init();
	MX_I2C1_Init();
	MX_I2S3_Init();
	MX_TIM7_Init();
	/* USER CODE BEGIN 2 */
	HAL_GPIO_WritePin(LD6_GPIO_Port, LD6_Pin, GPIO_PIN_SET);
	HAL_TIM_Base_Start_IT(&htim7);

	uint8_t playListIndex = PLAYLIST_INDEX;
	if(playListIndex >= PLAYLIST_COUNT) {
		userErrorHandler(1);
	}

	uint8_t filterIndex = (uint8_t)FILTER_INDEX;
	if (filterIndex >= FILTER_COUNT) {
		userErrorHandler(6);
	}
	AudioFilterId activeFilterId = (AudioFilterId)filterIndex;
	activeFilterIndex = filterIndex;

	const uint16_t *pDigitalAudioData = playList[playListIndex].data;
	uint16_t audioSize = playList[playListIndex].length;
	uint8_t isStereo = playList[playListIndex].isStereo;
	AudioTrackType trackType = playList[playListIndex].type;
	isStreamingTrack = (trackType == AUDIO_TRACK_SYNTH_CHIPTUNE) ? 1U : 0U;

	uint16_t codec_addr = CS43L22_DetectAndConfigure();
	if (codec_addr != 0U) {
		isFilterEnabled = INITIAL_FILTER_STATE;
		if (isStreamingTrack != 0U) {
			startStreamingAudio(codec_addr, activeFilterId, isFilterEnabled);
		} else {
			playAudio(codec_addr, activeFilterId, isFilterEnabled, pDigitalAudioData, audioSize, isStereo);
		}
		syncFilterLed(isFilterEnabled);
	} else {
		userErrorHandler(2);
	}
	/* USER CODE END 2 */

	/* Infinite loop */
	/* USER CODE BEGIN WHILE */
	GPIO_PinState stable_btn_state = HAL_GPIO_ReadPin(B1_GPIO_Port, B1_Pin);
	GPIO_PinState last_raw_btn_state = stable_btn_state;
	uint32_t last_edge_ms = HAL_GetTick();
	while (1) {
		/* USER CODE END WHILE */

		/* USER CODE BEGIN 3 */
		if (streamFirstHalfPending != 0U) {
			/*
			 * TRICKY: limpa a flag ANTES de sintetizar o bloco e executa __DSB() ao terminar.
			 * Se uma nova IRQ chegar durante a renderizacao, o proximo ciclo nao sera perdido e o DMA
			 * sempre enxergara os dados recem-gravados na SRAM.
			 */
			streamFirstHalfPending = 0U;
			renderStreamHalf(&audioBuffer[0], AUDIO_STREAM_HALF_LEN);
			__DSB();
		}
		if (streamSecondHalfPending != 0U) {
			streamSecondHalfPending = 0U;
			renderStreamHalf(&audioBuffer[AUDIO_STREAM_HALF_LEN], AUDIO_STREAM_HALF_LEN);
			__DSB();
		}

		GPIO_PinState raw_btn_state = HAL_GPIO_ReadPin(B1_GPIO_Port, B1_Pin);
		uint32_t now_ms = HAL_GetTick();
		if (raw_btn_state != last_raw_btn_state) {
			last_edge_ms = now_ms;
			last_raw_btn_state = raw_btn_state;
		}
		if (((now_ms - last_edge_ms) >= 50U) && (raw_btn_state != stable_btn_state)) {
			stable_btn_state = raw_btn_state;
			if (stable_btn_state == GPIO_PIN_SET) {
				isFilterEnabled = !isFilterEnabled;
				/* Em streaming nao paramos DMA nem codec: renderStreamHalf aplica crossfade no proximo bloco */
				if (isStreamingTrack == 0U) {
					playAudio(codec_addr, activeFilterId, isFilterEnabled, pDigitalAudioData, audioSize, isStereo);
				}
				syncFilterLed(isFilterEnabled);
			}
		}

	}
	/* USER CODE END 3 */
}

/**
 * @brief System Clock Configuration
 * @retval None
 */
void SystemClock_Config(void) {
	RCC_OscInitTypeDef RCC_OscInitStruct = { 0 };
	RCC_ClkInitTypeDef RCC_ClkInitStruct = { 0 };

	/** Configure the main internal regulator output voltage
	 */
	__HAL_RCC_PWR_CLK_ENABLE();
	__HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

	/** Initializes the RCC Oscillators according to the specified parameters
	 * in the RCC_OscInitTypeDef structure.
	 */
	RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSE;
	RCC_OscInitStruct.HSEState = RCC_HSE_ON;
	RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
	RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
	RCC_OscInitStruct.PLL.PLLM = 8;
	RCC_OscInitStruct.PLL.PLLN = 336;
	RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
	RCC_OscInitStruct.PLL.PLLQ = 7;
	if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK) {
		Error_Handler();
	}

	/** Initializes the CPU, AHB and APB buses clocks
	 */
	RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
			| RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
	RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
	RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
	RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
	RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

	if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK) {
		Error_Handler();
	}
}

/**
 * @brief I2C1 Initialization Function
 * @param None
 * @retval None
 */
static void MX_I2C1_Init(void) {

	/* USER CODE BEGIN I2C1_Init 0 */

	/* USER CODE END I2C1_Init 0 */

	/* USER CODE BEGIN I2C1_Init 1 */

	/* USER CODE END I2C1_Init 1 */
	hi2c1.Instance = I2C1;
	hi2c1.Init.ClockSpeed = 100000;
	hi2c1.Init.DutyCycle = I2C_DUTYCYCLE_2;
	hi2c1.Init.OwnAddress1 = 0;
	hi2c1.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
	hi2c1.Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
	hi2c1.Init.OwnAddress2 = 0;
	hi2c1.Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
	hi2c1.Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
	if (HAL_I2C_Init(&hi2c1) != HAL_OK) {
		Error_Handler();
	}
	/* USER CODE BEGIN I2C1_Init 2 */

	/* USER CODE END I2C1_Init 2 */

}

/**
 * @brief I2S3 Initialization Function
 * @param None
 * @retval None
 */
static void MX_I2S3_Init(void) {

	/* USER CODE BEGIN I2S3_Init 0 */

	/* USER CODE END I2S3_Init 0 */

	/* USER CODE BEGIN I2S3_Init 1 */

	/* USER CODE END I2S3_Init 1 */
	hi2s3.Instance = SPI3;
	hi2s3.Init.Mode = I2S_MODE_MASTER_TX;
	hi2s3.Init.Standard = I2S_STANDARD_PHILIPS;
	hi2s3.Init.DataFormat = I2S_DATAFORMAT_16B;
	hi2s3.Init.MCLKOutput = I2S_MCLKOUTPUT_ENABLE;
	hi2s3.Init.AudioFreq = I2S_AUDIOFREQ_48K;
	hi2s3.Init.CPOL = I2S_CPOL_LOW;
	hi2s3.Init.ClockSource = I2S_CLOCK_PLL;
	hi2s3.Init.FullDuplexMode = I2S_FULLDUPLEXMODE_DISABLE;
	if (HAL_I2S_Init(&hi2s3) != HAL_OK) {
		Error_Handler();
	}
	/* USER CODE BEGIN I2S3_Init 2 */

	/* USER CODE END I2S3_Init 2 */

}

/**
 * @brief TIM7 Initialization Function
 * @param None
 * @retval None
 */
static void MX_TIM7_Init(void) {

	/* USER CODE BEGIN TIM7_Init 0 */

	/* USER CODE END TIM7_Init 0 */

	TIM_MasterConfigTypeDef sMasterConfig = { 0 };

	/* USER CODE BEGIN TIM7_Init 1 */

	/* USER CODE END TIM7_Init 1 */
	htim7.Instance = TIM7;
	htim7.Init.Prescaler = 8399;
	htim7.Init.CounterMode = TIM_COUNTERMODE_UP;
	htim7.Init.Period = 4999;
	htim7.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
	if (HAL_TIM_Base_Init(&htim7) != HAL_OK) {
		Error_Handler();
	}
	sMasterConfig.MasterOutputTrigger = TIM_TRGO_UPDATE;
	sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
	if (HAL_TIMEx_MasterConfigSynchronization(&htim7, &sMasterConfig)
			!= HAL_OK) {
		Error_Handler();
	}
	/* USER CODE BEGIN TIM7_Init 2 */

	/* USER CODE END TIM7_Init 2 */

}

/**
 * Enable DMA controller clock
 */
static void MX_DMA_Init(void) {

	/* DMA controller clock enable */
	__HAL_RCC_DMA1_CLK_ENABLE();

	/* DMA interrupt init */
	/* DMA1_Stream5_IRQn interrupt configuration */
	HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 0, 0);
	HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);

}

/**
 * @brief GPIO Initialization Function
 * @param None
 * @retval None
 */
static void MX_GPIO_Init(void) {
	GPIO_InitTypeDef GPIO_InitStruct = { 0 };
	/* USER CODE BEGIN MX_GPIO_Init_1 */

	/* USER CODE END MX_GPIO_Init_1 */

	/* GPIO Ports Clock Enable */
	__HAL_RCC_GPIOE_CLK_ENABLE();
	__HAL_RCC_GPIOC_CLK_ENABLE();
	__HAL_RCC_GPIOH_CLK_ENABLE();
	__HAL_RCC_GPIOA_CLK_ENABLE();
	__HAL_RCC_GPIOB_CLK_ENABLE();
	__HAL_RCC_GPIOD_CLK_ENABLE();

	/*Configure GPIO pin Output Level */
	HAL_GPIO_WritePin(CS_I2C_SPI_GPIO_Port, CS_I2C_SPI_Pin, GPIO_PIN_RESET);

	/*Configure GPIO pin Output Level */
	HAL_GPIO_WritePin(OTG_FS_PowerSwitchOn_GPIO_Port, OTG_FS_PowerSwitchOn_Pin,
			GPIO_PIN_SET);

	/*Configure GPIO pin Output Level */
	HAL_GPIO_WritePin(GPIOD,
	LD4_Pin | LD3_Pin | LD5_Pin | LD6_Pin | Audio_RST_Pin, GPIO_PIN_RESET);

	/*Configure GPIO pin : CS_I2C_SPI_Pin */
	GPIO_InitStruct.Pin = CS_I2C_SPI_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
	HAL_GPIO_Init(CS_I2C_SPI_GPIO_Port, &GPIO_InitStruct);

	/*Configure GPIO pin : OTG_FS_PowerSwitchOn_Pin */
	GPIO_InitStruct.Pin = OTG_FS_PowerSwitchOn_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
	HAL_GPIO_Init(OTG_FS_PowerSwitchOn_GPIO_Port, &GPIO_InitStruct);

	/*Configure GPIO pin : B1_Pin */
	GPIO_InitStruct.Pin = B1_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	HAL_GPIO_Init(B1_GPIO_Port, &GPIO_InitStruct);

	/*Configure GPIO pin : BOOT1_Pin */
	GPIO_InitStruct.Pin = BOOT1_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	HAL_GPIO_Init(BOOT1_GPIO_Port, &GPIO_InitStruct);

	/*Configure GPIO pins : LD4_Pin LD3_Pin LD5_Pin LD6_Pin
	 Audio_RST_Pin */
	GPIO_InitStruct.Pin = LD4_Pin | LD3_Pin | LD5_Pin | LD6_Pin | Audio_RST_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
	HAL_GPIO_Init(GPIOD, &GPIO_InitStruct);

	/*Configure GPIO pin : OTG_FS_OverCurrent_Pin */
	GPIO_InitStruct.Pin = OTG_FS_OverCurrent_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	HAL_GPIO_Init(OTG_FS_OverCurrent_GPIO_Port, &GPIO_InitStruct);

	/*Configure GPIO pin : MEMS_INT2_Pin */
	GPIO_InitStruct.Pin = MEMS_INT2_Pin;
	GPIO_InitStruct.Mode = GPIO_MODE_EVT_RISING;
	GPIO_InitStruct.Pull = GPIO_NOPULL;
	HAL_GPIO_Init(MEMS_INT2_GPIO_Port, &GPIO_InitStruct);

	/* USER CODE BEGIN MX_GPIO_Init_2 */

	/* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
/**
 * @brief Callback de estouro de timer; alterna o LED azul (LD6) a cada 0,5 s no TIM7 como indicador de atividade.
 * @param htim Ponteiro para o handle do timer que gerou a interrupcao.
 * @retval None
 */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim) {
	if (htim->Instance == TIM7) {
		HAL_GPIO_TogglePin(LD6_GPIO_Port, LD6_Pin);
	}
}

/**
 * @brief Callback DMA de meia transferencia I2S; libera a primeira metade de audioBuffer para o proximo bloco.
 * @param hi2s Ponteiro para o handle da interface I2S que gerou a interrupcao.
 * @retval None
 */
void HAL_I2S_TxHalfCpltCallback(I2S_HandleTypeDef *hi2s) {
	/*
	 * TRICKY: quando HalfCplt dispara, o DMA acabou de transmitir a 1a metade [0..1199] e passou
	 * a ler a 2a metade [1200..2399], deixando a 1a metade livre para a CPU sobrescrever com seguranca.
	 */
	if ((hi2s->Instance == SPI3) && (isStreamingTrack != 0U)) {
		streamFirstHalfPending = 1U;
	}
}

/**
 * @brief Callback DMA de transferencia completa I2S; libera a segunda metade de audioBuffer para o proximo bloco.
 * @param hi2s Ponteiro para o handle da interface I2S que gerou a interrupcao.
 * @retval None
 */
void HAL_I2S_TxCpltCallback(I2S_HandleTypeDef *hi2s) {
	/*
	 * TRICKY: quando TxCplt dispara, o DMA acabou de transmitir a 2a metade [1200..2399] e deu a volta
	 * circular para a 1a metade [0..1199], deixando a 2a metade livre para a CPU sobrescrever.
	 */
	if ((hi2s->Instance == SPI3) && (isStreamingTrack != 0U)) {
		streamSecondHalfPending = 1U;
	}
}
/* USER CODE END 4 */

/**
 * @brief  This function is executed in case of error occurrence.
 * @retval None
 */
void Error_Handler(void) {
	/* USER CODE BEGIN Error_Handler_Debug */
	/* User can add his own implementation to report the HAL error return state */
	__disable_irq();
	while (1) {
	}
	/* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
