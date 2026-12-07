/*
 * audio_signals.c
 *
 *  Created on: 23 de nov. de 2026
 *      Author: isabe
 */

#include "userErrorsHandler.h"

volatile int16_t ERROR_CODE = 0;

/**
 * @brief Registra um codigo de erro fatal, acende o LED laranja (LD3) e interrompe a execucao em Error_Handler().
 * @param code Codigo do erro: 1 = indice fora da playlist, 2 = falha no codec CS43L22, 3 = tamanho de buffer invalido, 4 = falha ao parar DMA I2S, 5 = falha ao iniciar DMA I2S, 6 = indice de filtro fora da tabela.
 * @retval None
 */
void userErrorHandler(int16_t code) {
	ERROR_CODE = code;
	HAL_GPIO_WritePin(LD3_GPIO_Port, LD3_Pin, GPIO_PIN_SET);
	Error_Handler();
}

