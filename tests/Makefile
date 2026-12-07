CC := gcc
CFLAGS := -std=c11 -Wall -Wextra -Werror -O2
PYTEST ?= pytest
BIN_DIR := bin

DSP_BIN := $(BIN_DIR)/test_audio_dsp
CODEC_BIN := $(BIN_DIR)/test_cs43l22

.PHONY: all c-tests py-tests clean

all: c-tests py-tests

$(BIN_DIR):
	mkdir -p $(BIN_DIR)

$(DSP_BIN): test_audio_dsp.c ../STM32CubeIDE/Application/User/Core/audioFilters.c ../STM32CubeIDE/Application/User/Core/audio_signals.c ../STM32CubeIDE/Application/User/Core/audioSynth.c | $(BIN_DIR)
	$(CC) $(CFLAGS) -I../Core/Inc $^ -lm -o $@

$(CODEC_BIN): test_cs43l22.c ../STM32CubeIDE/Application/User/Core/CS43L22.c | $(BIN_DIR)
	$(CC) $(CFLAGS) -Imocks -I../Core/Inc $^ -o $@

c-tests: $(DSP_BIN) $(CODEC_BIN)
	./$(DSP_BIN)
	./$(CODEC_BIN)

py-tests:
	$(PYTEST) -v test_stm32_config.py

clean:
	rm -rf $(BIN_DIR)
