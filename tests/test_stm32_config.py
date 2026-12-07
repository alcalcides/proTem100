from __future__ import annotations

import re
import xml.etree.ElementTree as ET
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
CUBEIDE_DIR = REPO_ROOT / "STM32CubeIDE"


def parse_ioc(path: Path) -> dict[str, str]:
    entries: dict[str, str] = {}
    for raw_line in path.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        entries[key] = value
    return entries


def test_obsolete_duplicate_project_directory_removed() -> None:
    obsolete_dir = REPO_ROOT / "proTem100"

    assert not obsolete_dir.exists()


def test_cubeide_project_links_resolve_and_exclude_tests() -> None:
    project_xml = ET.parse(CUBEIDE_DIR / ".project").getroot()
    links = project_xml.findall("./linkedResources/link")

    assert len(links) > 0
    for link in links:
        name = link.findtext("name", default="")
        uri = link.findtext("locationURI", default="")
        assert "tests" not in name
        assert "tests" not in uri
        assert uri.startswith("PARENT-1-PROJECT_LOC/")
        rel_path = uri.removeprefix("PARENT-1-PROJECT_LOC/")
        assert (REPO_ROOT / rel_path).exists(), f"Missing linked file: {rel_path}"

    assert not (CUBEIDE_DIR / "tests").exists()


def test_cubeide_cproject_enables_hardware_fpu_and_valid_include_paths() -> None:
    cproject_xml = ET.parse(CUBEIDE_DIR / ".cproject").getroot()
    options = cproject_xml.findall(".//option")
    option_values = {
        opt.attrib.get("id", ""): opt.attrib.get("value", "") for opt in options
    }

    assert any("fpv4-sp-d16" in val for val in option_values.values())
    assert any(val.endswith(".hard") for val in option_values.values())

    include_options = [
        opt for opt in options if opt.attrib.get("valueType") == "includePath"
    ]
    assert len(include_options) >= 2
    for opt in include_options:
        for list_val in opt.findall("listOptionValue"):
            inc_path = list_val.attrib["value"]
            assert (CUBEIDE_DIR / "Debug" / inc_path).resolve().is_dir(), (
                f"Missing include path: {inc_path}"
            )


def test_i2s_clock_configuration_matches_48khz_across_ioc_and_hal() -> None:
    ioc = parse_ioc(REPO_ROOT / "proTem100.ioc")
    main_c = (REPO_ROOT / "Core/Src/main.c").read_text(encoding="utf-8")
    msp_c = (REPO_ROOT / "Core/Src/stm32f4xx_hal_msp.c").read_text(encoding="utf-8")

    plli2sn_match = re.search(r"PLLI2SN\s*=\s*(\d+)\s*;", msp_c)
    plli2sr_match = re.search(r"PLLI2SR\s*=\s*(\d+)\s*;", msp_c)

    assert ioc["I2S3.AudioFreq-Half_Duplex_Master"] == "I2S_AUDIOFREQ_48K"
    assert ioc["RCC.PLLI2SN"] == "258"
    assert ioc["RCC.PLLI2SR"] == "3"
    assert "hi2s3.Init.AudioFreq = I2S_AUDIOFREQ_48K;" in main_c
    assert plli2sn_match is not None and int(plli2sn_match.group(1)) == 258
    assert plli2sr_match is not None and int(plli2sr_match.group(1)) == 3

    hse_hz = int(ioc["RCC.HSE_VALUE"])
    pllm = int(ioc["RCC.PLLM"])
    plli2sn = int(plli2sn_match.group(1))
    plli2sr = int(plli2sr_match.group(1))
    i2s_clk = (hse_hz // pllm) * plli2sn // plli2sr
    packet_length = 32
    tmp = ((((i2s_clk // (packet_length * 8)) * 10) // 48000) + 5) // 10
    i2s_odd = tmp & 1
    i2s_div = (tmp - i2s_odd) // 2
    actual_fs = i2s_clk / (256.0 * (2 * i2s_div + i2s_odd))

    assert i2s_clk == 86_000_000
    assert abs(actual_fs - 48000.0) / 48000.0 < 0.0002


def test_i2s3_gpio_pins_configured_for_high_speed() -> None:
    ioc = parse_ioc(REPO_ROOT / "proTem100.ioc")
    msp_c = (REPO_ROOT / "Core/Src/stm32f4xx_hal_msp.c").read_text(encoding="utf-8")

    for pin in ("PA4", "PC7", "PC10", "PC12"):
        assert ioc[f"{pin}.GPIO_Speed"] == "GPIO_SPEED_FREQ_HIGH"

    i2s_msp_match = re.search(
        r"void HAL_I2S_MspInit\([^\)]*\)\s*\{(.*?)\n\}", msp_c, re.DOTALL
    )
    assert i2s_msp_match is not None
    i2s_msp_body = i2s_msp_match.group(1)
    assert i2s_msp_body.count("GPIO_SPEED_FREQ_HIGH") == 2
    assert "GPIO_SPEED_FREQ_LOW" not in i2s_msp_body


def test_main_flow_safety_invariants() -> None:
    main_c = (REPO_ROOT / "Core/Src/main.c").read_text(encoding="utf-8")
    err_h = (REPO_ROOT / "Core/Inc/userErrorsHandler.h").read_text(encoding="utf-8")
    err_c = (
        REPO_ROOT / "STM32CubeIDE/Application/User/Core/userErrorsHandler.c"
    ).read_text(encoding="utf-8")

    assert re.search(
        r"^uint16_t audioBuffer\[BUFFER_LENGTH\][^;]*__attribute__\(\(aligned\(4\)\)\);",
        main_c,
        re.MULTILINE,
    )
    assert "static uint16_t audioBuffer" not in main_c
    assert "volatile uint8_t isFilterEnabled = 0U;" in main_c
    assert "volatile uint8_t activeFilterIndex = 0U;" in main_c
    assert "#define FILTER_INDEX" in main_c
    assert "extern volatile int16_t ERROR_CODE;" in err_h
    assert "volatile int16_t ERROR_CODE = 0;" in err_c

    play_audio_match = re.search(
        r"static void playAudio\([^\)]*\)\s*\{(.*?)\n\}", main_c, re.DOTALL
    )
    assert play_audio_match is not None
    play_audio_body = play_audio_match.group(1)

    pwr_down_pos = play_audio_body.find("CS43L22_SafePowerDown")
    stop_pos = play_audio_body.find("HAL_I2S_DMAStop")
    filter_pos = play_audio_body.find("applyAudioFilterStereo")
    copy_pos = play_audio_body.find("copyAudioToRam")
    dsb_pos = play_audio_body.find("__DSB()")
    tx_pos = play_audio_body.find("HAL_I2S_Transmit_DMA")
    resume_pos = play_audio_body.find("CS43L22_ResumeOutput")

    assert (
        0
        <= pwr_down_pos
        < stop_pos
        < filter_pos
        < copy_pos
        < dsb_pos
        < tx_pos
        < resume_pos
    )
    assert "hdma_spi3_tx.State != HAL_DMA_STATE_READY" in play_audio_body
    assert "expandMonoToStereoInPlace" in play_audio_body
    assert "userErrorHandler(6)" in play_audio_body
    assert "BUFFER_LENGTH" in play_audio_body

    stream_match = re.search(
        r"static void startStreamingAudio\([^\)]*\)\s*\{(.*?)\n\}", main_c, re.DOTALL
    )
    assert stream_match is not None
    stream_body = stream_match.group(1)
    s_pwr_pos = stream_body.find("CS43L22_SafePowerDown")
    s_stop_pos = stream_body.find("HAL_I2S_DMAStop")
    s_reset_pos = stream_body.find("chiptuneSynthReset")
    s_freset_pos = stream_body.find("audioFilterStreamReset")
    s_render_pos = stream_body.find("renderStreamHalf")
    s_dsb_pos = stream_body.find("__DSB()")
    s_tx_pos = stream_body.find("HAL_I2S_Transmit_DMA")
    s_resume_pos = stream_body.find("CS43L22_ResumeOutput")
    assert (
        0
        <= s_pwr_pos
        < s_stop_pos
        < s_reset_pos
        < s_freset_pos
        < s_render_pos
        < s_dsb_pos
        < s_tx_pos
        < s_resume_pos
    )

    cfg_pos = main_c.find("CS43L22_DetectAndConfigure")
    play_call_pos = main_c.find("playAudio(codec_addr, activeFilterId", cfg_pos)
    stream_call_pos = main_c.find("startStreamingAudio(codec_addr, activeFilterId", cfg_pos)
    assert 0 <= cfg_pos < stream_call_pos < play_call_pos

    assert "HAL_I2S_TxHalfCpltCallback" in main_c
    assert "HAL_I2S_TxCpltCallback" in main_c
    assert "streamFirstHalfPending" in main_c
    assert "streamSecondHalfPending" in main_c
    assert "chiptuneSynthFillStereo" in main_c
    assert "stable_btn_state" in main_c
    assert "last_raw_btn_state" in main_c
    assert "syncFilterLed(isFilterEnabled);" in main_c
    assert "HAL_GPIO_TogglePin(LD5_GPIO_Port" not in main_c


def test_firmware_dsp_sources_have_no_libm_dependency() -> None:
    firmware_paths = (
        REPO_ROOT / "STM32CubeIDE/Application/User/Core/audioFilters.c",
        REPO_ROOT / "STM32CubeIDE/Application/User/Core/audioSynth.c",
        REPO_ROOT / "Core/Src/main.c",
    )
    for src_path in firmware_paths:
        content = src_path.read_text(encoding="utf-8")
        assert "math.h" not in content, f"Unexpected math.h dependency in {src_path}"
