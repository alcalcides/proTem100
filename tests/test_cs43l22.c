#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "CS43L22.h"

I2C_HandleTypeDef hi2c1;

typedef struct {
	uint16_t devAddr;
	uint8_t reg;
	uint8_t val;
} RegWriteEvent;

typedef struct {
	GPIO_PinState rstHistory[8];
	uint32_t rstCount;
	uint32_t delayCalls;
	uint8_t readyAddr1;
	uint8_t readyAddr2;
	uint8_t regs[256];
	RegWriteEvent writes[64];
	uint32_t writeCount;
	int32_t failWriteAt;
	int32_t failReadAt;
	uint32_t readCount;
	uint8_t readyCallsBeforeInit;
} MockBus;

static MockBus g_bus;

static void resetMockBus(void) {
	memset(&g_bus, 0, sizeof(g_bus));
	g_bus.readyAddr1 = 1U;
	g_bus.failWriteAt = -1;
	g_bus.failReadAt = -1;
}

void HAL_GPIO_WritePin(GPIO_TypeDef *GPIOx, uint16_t GPIO_Pin, GPIO_PinState PinState) {
	assert(GPIOx == Audio_RST_GPIO_Port);
	assert(GPIO_Pin == Audio_RST_Pin);
	if (g_bus.rstCount < 8U) {
		g_bus.rstHistory[g_bus.rstCount++] = PinState;
	}
}

void HAL_Delay(uint32_t Delay) {
	assert(Delay > 0U);
	g_bus.delayCalls++;
}

HAL_StatusTypeDef HAL_I2C_IsDeviceReady(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint32_t Trials, uint32_t Timeout) {
	assert(hi2c == &hi2c1);
	assert(Trials > 0U);
	assert(Timeout > 0U);
	if (g_bus.rstCount < 2U) {
		g_bus.readyCallsBeforeInit++;
	}
	if ((DevAddress == CS43L22_I2C_ADDR_1) && g_bus.readyAddr1) {
		return HAL_OK;
	}
	if ((DevAddress == CS43L22_I2C_ADDR_2) && g_bus.readyAddr2) {
		return HAL_OK;
	}
	return HAL_ERROR;
}

HAL_StatusTypeDef HAL_I2C_Mem_Write(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint16_t MemAddress, uint16_t MemAddSize, uint8_t *pData, uint16_t Size, uint32_t Timeout) {
	assert(hi2c == &hi2c1);
	assert(MemAddSize == I2C_MEMADD_SIZE_8BIT);
	assert(pData != NULL);
	assert(Size == 1U);
	assert(Timeout > 0U);

	if ((g_bus.failWriteAt >= 0) && ((int32_t)g_bus.writeCount == g_bus.failWriteAt)) {
		return HAL_ERROR;
	}
	g_bus.regs[MemAddress & 0xFFU] = *pData;
	if (g_bus.writeCount < 64U) {
		g_bus.writes[g_bus.writeCount].devAddr = DevAddress;
		g_bus.writes[g_bus.writeCount].reg = (uint8_t)(MemAddress & 0xFFU);
		g_bus.writes[g_bus.writeCount].val = *pData;
	}
	g_bus.writeCount++;
	return HAL_OK;
}

HAL_StatusTypeDef HAL_I2C_Mem_Read(I2C_HandleTypeDef *hi2c, uint16_t DevAddress, uint16_t MemAddress, uint16_t MemAddSize, uint8_t *pData, uint16_t Size, uint32_t Timeout) {
	assert(hi2c == &hi2c1);
	(void)DevAddress;
	assert(MemAddSize == I2C_MEMADD_SIZE_8BIT);
	assert(pData != NULL);
	assert(Size == 1U);
	assert(Timeout > 0U);

	if ((g_bus.failReadAt >= 0) && ((int32_t)g_bus.readCount == g_bus.failReadAt)) {
		return HAL_ERROR;
	}
	*pData = g_bus.regs[MemAddress & 0xFFU];
	g_bus.readCount++;
	return HAL_OK;
}

static int findRegWrite(uint8_t reg, uint32_t occurrence, uint8_t *outVal) {
	uint32_t seen = 0U;
	for (uint32_t i = 0U; i < g_bus.writeCount; i++) {
		if (g_bus.writes[i].reg == reg) {
			if (seen == occurrence) {
				*outVal = g_bus.writes[i].val;
				return 1;
			}
			seen++;
		}
	}
	return 0;
}

static void testResetPulseAndRegisterConfiguration(void) {
	uint16_t addr;
	uint8_t reg32First = 0U;
	uint8_t reg32Second = 0U;

	resetMockBus();
	g_bus.regs[0x32] = 0x3AU;

	addr = CS43L22_DetectAndConfigure();
	assert(addr == CS43L22_I2C_ADDR_1);
	assert(g_bus.readyCallsBeforeInit == 0U);
	assert(g_bus.rstCount == 2U);
	assert(g_bus.rstHistory[0] == GPIO_PIN_RESET);
	assert(g_bus.rstHistory[1] == GPIO_PIN_SET);
	assert(g_bus.delayCalls >= 2U);

	assert(findRegWrite(0x32U, 0U, &reg32First));
	assert(findRegWrite(0x32U, 1U, &reg32Second));
	assert(reg32First == 0xBAU);
	assert(reg32Second == 0x3AU);

	assert(g_bus.regs[CS43L22_REG_INTERFACE_CTL1] == 0x07U);
	assert(g_bus.regs[CS43L22_REG_CLOCKING_CTL] == 0x80U);
	assert(g_bus.regs[CS43L22_REG_POWER_CTL2] == 0xAFU);
	assert(g_bus.regs[CS43L22_REG_PCM_A_VOL] == 0x00U);
	assert(g_bus.regs[CS43L22_REG_PCM_B_VOL] == 0x00U);
	assert(g_bus.regs[CS43L22_REG_MASTER_A_VOL] == 0xDAU);
	assert(g_bus.regs[CS43L22_REG_MASTER_B_VOL] == 0xDAU);
	assert(g_bus.regs[CS43L22_REG_PLAYBACK_CTL2] == 0x00U);
	assert(g_bus.regs[CS43L22_REG_POWER_CTL1] == 0x01U);

	assert(CS43L22_PowerUp(addr) == HAL_OK);
	assert(g_bus.regs[CS43L22_REG_POWER_CTL1] == 0x9EU);
}

static void testAddressFallbackAndErrorHandling(void) {
	uint16_t addr;

	resetMockBus();
	g_bus.readyAddr1 = 0U;
	g_bus.readyAddr2 = 1U;
	addr = CS43L22_DetectAndInit();
	assert(addr == CS43L22_I2C_ADDR_2);
	assert(g_bus.regs[CS43L22_REG_POWER_CTL1] == 0x9EU);

	resetMockBus();
	g_bus.readyAddr1 = 0U;
	g_bus.readyAddr2 = 0U;
	assert(CS43L22_DetectAndConfigure() == 0U);

	resetMockBus();
	g_bus.failWriteAt = 3;
	assert(CS43L22_DetectAndConfigure() == 0U);

	resetMockBus();
	g_bus.failReadAt = 0;
	assert(CS43L22_DetectAndConfigure() == 0U);

	resetMockBus();
	assert(CS43L22_ReadReg(CS43L22_I2C_ADDR_1, 0x32U, NULL) == HAL_ERROR);
}

static void testSafePowerDownAndResumeSequence(void) {
	uint32_t startWrite;
	uint32_t startDelay;
	uint8_t dummy = 0xAAU;

	resetMockBus();
	assert(CS43L22_WriteReg(0U, CS43L22_REG_POWER_CTL1, 0x9EU) == HAL_ERROR);
	assert(CS43L22_ReadReg(0U, 0x32U, &dummy) == HAL_ERROR);
	assert(dummy == 0xAAU);
	assert(g_bus.writeCount == 0U);
	assert(g_bus.readCount == 0U);

	startWrite = g_bus.writeCount;
	startDelay = g_bus.delayCalls;
	assert(CS43L22_SafePowerDown(CS43L22_I2C_ADDR_1) == HAL_OK);
	assert(g_bus.writeCount == startWrite + 4U);
	assert(g_bus.writes[startWrite + 0U].reg == CS43L22_REG_PLAYBACK_CTL2);
	assert(g_bus.writes[startWrite + 0U].val == 0xF0U);
	assert(g_bus.writes[startWrite + 1U].reg == CS43L22_REG_ANALOG_ZC_SR);
	assert(g_bus.writes[startWrite + 1U].val == 0x00U);
	assert(g_bus.writes[startWrite + 2U].reg == CS43L22_REG_MISC_CTL);
	assert(g_bus.writes[startWrite + 2U].val == 0x00U);
	assert(g_bus.writes[startWrite + 3U].reg == CS43L22_REG_POWER_CTL1);
	assert(g_bus.writes[startWrite + 3U].val == 0x9FU);
	assert(g_bus.delayCalls >= startDelay + 1U);

	startWrite = g_bus.writeCount;
	startDelay = g_bus.delayCalls;
	assert(CS43L22_ResumeOutput(CS43L22_I2C_ADDR_1) == HAL_OK);
	assert(g_bus.writeCount == startWrite + 3U);
	assert(g_bus.writes[startWrite + 0U].reg == CS43L22_REG_MISC_CTL);
	assert(g_bus.writes[startWrite + 0U].val == 0x02U);
	assert(g_bus.writes[startWrite + 1U].reg == CS43L22_REG_PLAYBACK_CTL2);
	assert(g_bus.writes[startWrite + 1U].val == 0x00U);
	assert(g_bus.writes[startWrite + 2U].reg == CS43L22_REG_POWER_CTL1);
	assert(g_bus.writes[startWrite + 2U].val == 0x9EU);
	assert(g_bus.delayCalls >= startDelay + 1U);

	for (int32_t failIdx = 0; failIdx < 4; failIdx++) {
		resetMockBus();
		g_bus.failWriteAt = failIdx;
		assert(CS43L22_SafePowerDown(CS43L22_I2C_ADDR_1) == HAL_ERROR);
	}

	for (int32_t failIdx = 0; failIdx < 3; failIdx++) {
		resetMockBus();
		g_bus.failWriteAt = failIdx;
		assert(CS43L22_ResumeOutput(CS43L22_I2C_ADDR_1) == HAL_ERROR);
	}
}

int main(void) {
	testResetPulseAndRegisterConfiguration();
	testAddressFallbackAndErrorHandling();
	testSafePowerDownAndResumeSequence();
	printf("test_cs43l22: all assertions passed.\n");
	return 0;
}
