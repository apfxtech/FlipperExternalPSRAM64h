#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef PSRAM64H_TEST_BYTES
#define PSRAM64H_TEST_BYTES (256UL * 1024UL)
#endif

typedef struct {
    bool ok;
    size_t size;
    size_t tested_size;
    uint8_t id[8];
    uint32_t speed_hz;
    bool dma_used;
    uint32_t write_kib_s;
    uint32_t read_kib_s;
    uint32_t avg_read_us_x100;
    uint32_t checksum;
    uint32_t first_error_offset;
    uint32_t expected;
    uint32_t actual;
    char failed_step[24];
} Psram64hTestResult;

void psram64h_test_run(Psram64hTestResult* result);
