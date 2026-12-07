#include "CS43L22.h"
#include <stddef.h>

extern I2C_HandleTypeDef hi2c1;

/**
 * @brief Escreve 1 byte em um registrador do codec CS43L22 via I2C1.
 * @param devAddr Endereco I2C do codec no formato HAL (0x94 ou 0x96).
 * @param reg Endereco do registrador interno do CS43L22.
 * @param val Byte a ser gravado no registrador.
 * @retval Status HAL da escrita I2C (HAL_OK em caso de sucesso).
 */
HAL_StatusTypeDef CS43L22_WriteReg(uint16_t devAddr, uint8_t reg, uint8_t val) {
	if (devAddr == 0U) {
		return HAL_ERROR;
	}
	return HAL_I2C_Mem_Write(&hi2c1, devAddr, reg, I2C_MEMADD_SIZE_8BIT, &val, 1U, 100U);
}

/**
 * @brief Le 1 byte de um registrador do codec CS43L22 via I2C1.
 * @param devAddr Endereco I2C do codec no formato HAL (0x94 ou 0x96).
 * @param reg Endereco do registrador interno do CS43L22.
 * @param val Ponteiro de saida que recebe o byte lido.
 * @retval Status HAL da leitura I2C (HAL_OK em caso de sucesso, HAL_ERROR se devAddr for 0, val for NULL ou em falha I2C).
 */
HAL_StatusTypeDef CS43L22_ReadReg(uint16_t devAddr, uint8_t reg, uint8_t *val) {
	if ((devAddr == 0U) || (val == NULL)) {
		return HAL_ERROR;
	}
	return HAL_I2C_Mem_Read(&hi2c1, devAddr, reg, I2C_MEMADD_SIZE_8BIT, val, 1U, 100U);
}

/**
 * @brief Executa reset por hardware, sonda o endereco I2C e configura o codec mantendo-o em power-down para aguardar o MCLK.
 * @retval Endereco HAL detectado (0x94 ou 0x96), ou 0 em caso de falha de deteccao ou comunicacao I2C.
 */
uint16_t CS43L22_DetectAndConfigure(void) {
	uint16_t addr = 0U;

	CS43L22_Initialize();

	addr = CS43L22_DetectAddress();
	if (addr == 0U) {
		return 0U;
	}

	if (CS43L22_PowerDown(addr) != HAL_OK) {
		return 0U;
	}
	if (CS43L22_InitialSetUp(addr) != HAL_OK) {
		return 0U;
	}
	if (CS43L22_SetUpOutput(addr) != HAL_OK) {
		return 0U;
	}

	return addr;
}

/**
 * @brief Detecta, configura e energiza completamente o codec CS43L22.
 * @retval Endereco HAL detectado (0x94 ou 0x96), ou 0 em caso de falha.
 */
uint16_t CS43L22_DetectAndInit(void) {
	uint16_t addr = CS43L22_DetectAndConfigure();

	if (addr == 0U) {
		return 0U;
	}
	if (CS43L22_PowerUp(addr) != HAL_OK) {
		return 0U;
	}
	HAL_Delay(5U);

	return addr;
}

/**
 * @brief Pulsa o pino de reset (Audio_RST / PD4) por 5 ms em nivel baixo e alto para inicializar o CS43L22 e amostrar AD0.
 * @retval None
 */
void CS43L22_Initialize(void) {
	HAL_GPIO_WritePin(Audio_RST_GPIO_Port, Audio_RST_Pin, GPIO_PIN_RESET);
	HAL_Delay(5U);
	HAL_GPIO_WritePin(Audio_RST_GPIO_Port, Audio_RST_Pin, GPIO_PIN_SET);
	HAL_Delay(5U);
}

/**
 * @brief Sonda os dois enderecos I2C possiveis do CS43L22 (AD0 = 0 ou AD0 = 1).
 * @retval Endereco HAL detectado (0x94 ou 0x96), ou 0 se nenhum responder.
 */
uint16_t CS43L22_DetectAddress(void) {
	if (HAL_I2C_IsDeviceReady(&hi2c1, CS43L22_I2C_ADDR_1, 3U, 100U) == HAL_OK) {
		return CS43L22_I2C_ADDR_1;
	}
	if (HAL_I2C_IsDeviceReady(&hi2c1, CS43L22_I2C_ADDR_2, 3U, 100U) == HAL_OK) {
		return CS43L22_I2C_ADDR_2;
	}
	return 0U;
}

/**
 * @brief Coloca o estagio analogico do codec CS43L22 em modo power-down durante a configuracao.
 * @param devAddr Endereco I2C do codec no formato HAL (0x94 ou 0x96).
 * @retval Status HAL da operacao I2C.
 */
HAL_StatusTypeDef CS43L22_PowerDown(uint16_t devAddr) {
	return CS43L22_WriteReg(devAddr, CS43L22_REG_POWER_CTL1, 0x01U);
}

/**
 * @brief Aplica a sequencia obrigatoria de inicializacao do datasheet (Secao 4.11), incluindo read-modify-write no bit 7 de 0x32.
 * @param devAddr Endereco I2C do codec no formato HAL (0x94 ou 0x96).
 * @retval Status HAL da operacao I2C.
 */
HAL_StatusTypeDef CS43L22_InitialSetUp(uint16_t devAddr) {
	uint8_t reg32 = 0U;

	if (CS43L22_WriteReg(devAddr, 0x00U, 0x99U) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, 0x47U, 0x80U) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_ReadReg(devAddr, 0x32U, &reg32) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, 0x32U, (uint8_t)(reg32 | 0x80U)) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_ReadReg(devAddr, 0x32U, &reg32) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, 0x32U, (uint8_t)(reg32 & (uint8_t)~0x80U)) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, 0x00U, 0x00U) != HAL_OK) {
		return HAL_ERROR;
	}

	return HAL_OK;
}

/**
 * @brief Configura interface I2S Philips 16 bits escravo, deteccao automatica de clock, saida de fone, PCM em 0 dB e master em -19 dB.
 * @param devAddr Endereco I2C do codec no formato HAL (0x94 ou 0x96).
 * @retval Status HAL da operacao I2C.
 */
HAL_StatusTypeDef CS43L22_SetUpOutput(uint16_t devAddr) {
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_INTERFACE_CTL1, 0x07U) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_CLOCKING_CTL, 0x80U) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_POWER_CTL2, 0xAFU) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_PCM_A_VOL, 0x00U) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_PCM_B_VOL, 0x00U) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_MASTER_A_VOL, 0xDAU) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_MASTER_B_VOL, 0xDAU) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_PLAYBACK_CTL2, 0x00U) != HAL_OK) {
		return HAL_ERROR;
	}

	return HAL_OK;
}

/**
 * @brief Liga o estagio de potencia de saida do codec (registrador 0x02 = 0x9E); deve ser chamado com o MCLK ja ativo.
 * @param devAddr Endereco I2C do codec no formato HAL (0x94 ou 0x96).
 * @retval Status HAL da operacao I2C.
 */
HAL_StatusTypeDef CS43L22_PowerUp(uint16_t devAddr) {
	return CS43L22_WriteReg(devAddr, CS43L22_REG_POWER_CTL1, 0x9EU);
}

/**
 * @brief Executa a sequencia de desligamento seguro (Datasheet Secao 4.10) silenciando saidas, desabilitando rampas e aguardando antes de parar o MCLK.
 * @param devAddr Endereco I2C do codec no formato HAL (0x94 ou 0x96).
 * @retval Status HAL da operacao I2C.
 */
HAL_StatusTypeDef CS43L22_SafePowerDown(uint16_t devAddr) {
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_PLAYBACK_CTL2, 0xF0U) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_ANALOG_ZC_SR, 0x00U) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_MISC_CTL, 0x00U) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_POWER_CTL1, 0x9FU) != HAL_OK) {
		return HAL_ERROR;
	}
	HAL_Delay(1U);

	return HAL_OK;
}

/**
 * @brief Reativa o estagio de potencia, restaura soft-ramp digital e remove o mute de saida com MCLK ativo.
 * @param devAddr Endereco I2C do codec no formato HAL (0x94 ou 0x96).
 * @retval Status HAL da operacao I2C.
 */
HAL_StatusTypeDef CS43L22_ResumeOutput(uint16_t devAddr) {
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_MISC_CTL, 0x02U) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_WriteReg(devAddr, CS43L22_REG_PLAYBACK_CTL2, 0x00U) != HAL_OK) {
		return HAL_ERROR;
	}
	if (CS43L22_PowerUp(devAddr) != HAL_OK) {
		return HAL_ERROR;
	}
	HAL_Delay(5U);

	return HAL_OK;
}
