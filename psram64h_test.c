#include "psram64h_test.h"

#include "psram64h.h"

#include <furi.h>
#include <furi_hal.h>
#include <string.h>

#define PSRAM64H_TEST_CHUNK_SIZE      (256U)
#define PSRAM64H_LATENCY_SAMPLES      (64UL)
#define PSRAM64H_TEST_DMA_THRESHOLD   (128U)
#define PSRAM64H_TEST_SPI_SPEED       Psram64hSpiSpeed16M

static uint8_t psram64h_test_tx[PSRAM64H_TEST_CHUNK_SIZE];
static uint8_t psram64h_test_rx[PSRAM64H_TEST_CHUNK_SIZE];

static uint32_t psram64h_lfsr_next(uint32_t value) {
    value ^= value << 13;
    value ^= value >> 17;
    value ^= value << 5;
    return value;
}

static void psram64h_set_error(
    Psram64hTestResult* result,
    const char* step,
    uint32_t offset,
    uint32_t expected,
    uint32_t actual) {
    if(result->ok) {
        result->ok = false;
        result->first_error_offset = offset;
        result->expected = expected;
        result->actual = actual;
        strlcpy(result->failed_step, step, sizeof(result->failed_step));
    }
}

static bool psram64h_id_is_present(const uint8_t id[8]) {
    bool all_zero = true;
    bool all_ff = true;

    for(size_t i = 0; i < 8; i++) {
        all_zero &= (id[i] == 0x00U);
        all_ff &= (id[i] == 0xFFU);
    }

    return !(all_zero || all_ff);
}

static uint32_t psram64h_kib_per_second(size_t bytes, uint32_t cycles) {
    if(cycles == 0) return 0;
    return (uint32_t)(((uint64_t)bytes * (uint64_t)SystemCoreClock) / ((uint64_t)cycles * 1024ULL));
}

static bool psram64h_walking_data(Psram64h* psram, Psram64hTestResult* result) {
    for(uint32_t bit = 0; bit < 32; bit++) {
        uint32_t actual = 0;
        const uint32_t pattern = 1UL << bit;
        if(!psram64h_write_u32(psram, 0, pattern) || !psram64h_read_u32(psram, 0, &actual)) {
            psram64h_set_error(result, "spi-transfer", 0, pattern, actual);
            return false;
        }
        if(actual != pattern) {
            psram64h_set_error(result, "walking-data", 0, pattern, actual);
            return false;
        }

        const uint32_t inverted = ~pattern;
        if(!psram64h_write_u32(psram, 0, inverted) ||
           !psram64h_read_u32(psram, 0, &actual)) {
            psram64h_set_error(result, "spi-transfer", 0, inverted, actual);
            return false;
        }
        if(actual != inverted) {
            psram64h_set_error(result, "walking-data", 0, inverted, actual);
            return false;
        }
    }

    return true;
}

static bool psram64h_address_test(Psram64h* psram, Psram64hTestResult* result) {
    for(uint32_t offset = 4; offset < result->size; offset <<= 1) {
        const uint32_t value = 0x13572468UL ^ offset;
        if(!psram64h_write_u32(psram, offset, value)) {
            psram64h_set_error(result, "address-write", offset, value, 0);
            return false;
        }
    }

    if(!psram64h_write_u32(psram, 0, 0x24681357UL)) {
        psram64h_set_error(result, "address-write", 0, 0x24681357UL, 0);
        return false;
    }

    for(uint32_t offset = 4; offset < result->size; offset <<= 1) {
        uint32_t actual = 0;
        const uint32_t expected = 0x13572468UL ^ offset;
        if(!psram64h_read_u32(psram, offset, &actual)) {
            psram64h_set_error(result, "address-read", offset, expected, actual);
            return false;
        }
        if(actual != expected) {
            psram64h_set_error(result, "address-bus", offset, expected, actual);
            return false;
        }
    }

    uint32_t actual = 0;
    if(!psram64h_read_u32(psram, 0, &actual) || (actual != 0x24681357UL)) {
        psram64h_set_error(result, "address-bus", 0, 0x24681357UL, actual);
        return false;
    }

    return true;
}

static bool psram64h_pattern_test(Psram64h* psram, Psram64hTestResult* result, uint32_t pattern) {
    uint8_t* tx = psram64h_test_tx;
    uint8_t* rx = psram64h_test_rx;

    for(size_t i = 0; i < PSRAM64H_TEST_CHUNK_SIZE; i += 4) {
        tx[i] = (uint8_t)pattern;
        tx[i + 1] = (uint8_t)(pattern >> 8);
        tx[i + 2] = (uint8_t)(pattern >> 16);
        tx[i + 3] = (uint8_t)(pattern >> 24);
    }

    for(uint32_t offset = 0; offset < result->tested_size; offset += PSRAM64H_TEST_CHUNK_SIZE) {
        if(!psram64h_write(psram, offset, tx, PSRAM64H_TEST_CHUNK_SIZE)) {
            psram64h_set_error(result, "pattern-write", offset, pattern, 0);
            return false;
        }
    }

    for(uint32_t offset = 0; offset < result->tested_size; offset += PSRAM64H_TEST_CHUNK_SIZE) {
        if(!psram64h_read(psram, offset, rx, PSRAM64H_TEST_CHUNK_SIZE)) {
            psram64h_set_error(result, "pattern-read", offset, pattern, 0);
            return false;
        }

        for(size_t i = 0; i < PSRAM64H_TEST_CHUNK_SIZE; i += 4) {
            const uint32_t actual = ((uint32_t)rx[i]) | ((uint32_t)rx[i + 1] << 8) |
                                    ((uint32_t)rx[i + 2] << 16) | ((uint32_t)rx[i + 3] << 24);
            if(actual != pattern) {
                psram64h_set_error(result, "pattern", offset + i, pattern, actual);
                return false;
            }
        }
    }

    return true;
}

static bool psram64h_prbs_test(Psram64h* psram, Psram64hTestResult* result) {
    uint8_t* tx = psram64h_test_tx;
    uint8_t* rx = psram64h_test_rx;
    uint32_t value = 0x1ACEB00CUL;

    for(uint32_t offset = 0; offset < result->tested_size; offset += PSRAM64H_TEST_CHUNK_SIZE) {
        for(size_t i = 0; i < PSRAM64H_TEST_CHUNK_SIZE; i += 4) {
            value = psram64h_lfsr_next(value);
            const uint32_t pattern = value ^ (offset + i);
            tx[i] = (uint8_t)pattern;
            tx[i + 1] = (uint8_t)(pattern >> 8);
            tx[i + 2] = (uint8_t)(pattern >> 16);
            tx[i + 3] = (uint8_t)(pattern >> 24);
        }

        if(!psram64h_write(psram, offset, tx, PSRAM64H_TEST_CHUNK_SIZE)) {
            psram64h_set_error(result, "prbs-write", offset, 0, 0);
            return false;
        }
    }

    value = 0x1ACEB00CUL;
    for(uint32_t offset = 0; offset < result->tested_size; offset += PSRAM64H_TEST_CHUNK_SIZE) {
        if(!psram64h_read(psram, offset, rx, PSRAM64H_TEST_CHUNK_SIZE)) {
            psram64h_set_error(result, "prbs-read", offset, 0, 0);
            return false;
        }

        for(size_t i = 0; i < PSRAM64H_TEST_CHUNK_SIZE; i += 4) {
            value = psram64h_lfsr_next(value);
            const uint32_t expected = value ^ (offset + i);
            const uint32_t actual = ((uint32_t)rx[i]) | ((uint32_t)rx[i + 1] << 8) |
                                    ((uint32_t)rx[i + 2] << 16) | ((uint32_t)rx[i + 3] << 24);
            if(actual != expected) {
                psram64h_set_error(result, "prbs", offset + i, expected, actual);
                return false;
            }
        }
    }

    return true;
}

static void psram64h_measure_speed(Psram64h* psram, Psram64hTestResult* result) {
    uint8_t* buffer = psram64h_test_tx;
    uint32_t checksum = 0;

    for(size_t i = 0; i < PSRAM64H_TEST_CHUNK_SIZE; i++) {
        buffer[i] = (uint8_t)(0xA5U ^ i);
    }

    uint32_t started = DWT->CYCCNT;
    for(uint32_t offset = 0; offset < result->tested_size; offset += PSRAM64H_TEST_CHUNK_SIZE) {
        if(!psram64h_write(psram, offset, buffer, PSRAM64H_TEST_CHUNK_SIZE)) {
            psram64h_set_error(result, "speed-write", offset, 0, 0);
            return;
        }
    }
    result->write_kib_s = psram64h_kib_per_second(result->tested_size, DWT->CYCCNT - started);

    started = DWT->CYCCNT;
    for(uint32_t offset = 0; offset < result->tested_size; offset += PSRAM64H_TEST_CHUNK_SIZE) {
        if(!psram64h_read(psram, offset, buffer, PSRAM64H_TEST_CHUNK_SIZE)) {
            psram64h_set_error(result, "speed-read", offset, 0, 0);
            return;
        }
        for(size_t i = 0; i < PSRAM64H_TEST_CHUNK_SIZE; i++) {
            checksum += buffer[i];
        }
    }
    result->read_kib_s = psram64h_kib_per_second(result->tested_size, DWT->CYCCNT - started);

    uint32_t seed = 0xC001D00DUL;
    uint32_t cycles = 0;
    for(size_t i = 0; i < PSRAM64H_LATENCY_SAMPLES; i++) {
        seed = psram64h_lfsr_next(seed);
        const uint32_t address = (seed % (result->size - 4UL)) & ~3UL;
        started = DWT->CYCCNT;
        uint32_t value = 0;
        if(!psram64h_read_u32(psram, address, &value)) {
            psram64h_set_error(result, "latency-read", address, 0, 0);
            return;
        }
        cycles += DWT->CYCCNT - started;
        checksum ^= value;
    }

    result->avg_read_us_x100 =
        (uint32_t)(((uint64_t)cycles * 100000000ULL) / ((uint64_t)SystemCoreClock * PSRAM64H_LATENCY_SAMPLES));
    result->checksum = checksum;
}

void psram64h_test_run(Psram64hTestResult* result) {
    furi_assert(result);

    memset(result, 0, sizeof(Psram64hTestResult));
    result->ok = true;
    result->size = PSRAM64H_SIZE_BYTES;
    result->tested_size = PSRAM64H_TEST_BYTES;
    strlcpy(result->failed_step, "none", sizeof(result->failed_step));

    if(result->tested_size > result->size) result->tested_size = result->size;
    result->tested_size &= ~(PSRAM64H_TEST_CHUNK_SIZE - 1UL);

    Psram64hConfig config;
    psram64h_config_default(&config);
    config.speed = PSRAM64H_TEST_SPI_SPEED;
    config.dma_threshold = PSRAM64H_TEST_DMA_THRESHOLD;

    Psram64h psram;
    if(!psram64h_begin(&psram, &config)) {
        psram64h_set_error(result, "begin", 0, 1, 0);
        return;
    }

    result->speed_hz = psram.speed_hz;

    if(!psram64h_reset(&psram)) {
        psram64h_set_error(result, "reset", 0, 1, 0);
    } else if(!psram64h_read_id(&psram, result->id)) {
        psram64h_set_error(result, "read-id", 0, 1, 0);
    } else if(!psram64h_id_is_present(result->id)) {
        psram64h_set_error(result, "bad-id", 0, 0xA0, result->id[0]);
    } else if(!psram64h_walking_data(&psram, result)) {
    } else if(!psram64h_address_test(&psram, result)) {
    } else {
        const uint32_t patterns[] = {
            0x00000000UL,
            0xFFFFFFFFUL,
            0xAAAAAAAAUL,
            0x55555555UL,
        };

        for(size_t i = 0; result->ok && (i < COUNT_OF(patterns)); i++) {
            if(!psram64h_pattern_test(&psram, result, patterns[i])) break;
            furi_thread_yield();
        }

        if(result->ok && psram64h_prbs_test(&psram, result)) {
            psram64h_measure_speed(&psram, result);
        }
    }

    result->dma_used = psram.dma_used;
    psram64h_end(&psram);
}
