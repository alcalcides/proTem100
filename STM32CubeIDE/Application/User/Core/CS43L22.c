#include "CS43L22.h"
#include <stddef.h>

extern I2C_HandleTypeDef hi2c1;

HAL_StatusTypeDef CS43L22_WriteReg(uint16_t devAddr, uint8_t reg, uint8_t val) {
	return HAL_I2C_Mem_Write(&hi2c1, devAddr, reg, I2C_MEMADD_SIZE_8BIT, &val, 1U, 100U);
}

HAL_StatusTypeDef CS43L22_ReadReg(uint16_t devAddr, uint8_t reg, uint8_t *val) {
	if (val == NULL) {
		return HAL_ERROR;
	}
	return HAL_I2C_Mem_Read(&hi2c1, devAddr, reg, I2C_MEMADD_SIZE_8BIT, val, 1U, 100U);
}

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

void CS43L22_Initialize(void) {
	HAL_GPIO_WritePin(Audio_RST_GPIO_Port, Audio_RST_Pin, GPIO_PIN_RESET);
	HAL_Delay(5U);
	HAL_GPIO_WritePin(Audio_RST_GPIO_Port, Audio_RST_Pin, GPIO_PIN_SET);
	HAL_Delay(5U);
}

uint16_t CS43L22_DetectAddress(void) {
	if (HAL_I2C_IsDeviceReady(&hi2c1, CS43L22_I2C_ADDR_1, 3U, 100U) == HAL_OK) {
		return CS43L22_I2C_ADDR_1;
	}
	if (HAL_I2C_IsDeviceReady(&hi2c1, CS43L22_I2C_ADDR_2, 3U, 100U) == HAL_OK) {
		return CS43L22_I2C_ADDR_2;
	}
	return 0U;
}

HAL_StatusTypeDef CS43L22_PowerDown(uint16_t devAddr) {
	return CS43L22_WriteReg(devAddr, CS43L22_REG_POWER_CTL1, 0x01U);
}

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

	return HAL_OK;
}

HAL_StatusTypeDef CS43L22_PowerUp(uint16_t devAddr) {
	return CS43L22_WriteReg(devAddr, CS43L22_REG_POWER_CTL1, 0x9EU);
}
