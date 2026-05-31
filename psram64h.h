#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PSRAM64H_SIZE_BYTES (8UL * 1024UL * 1024UL)

typedef enum {
    Psram64hSpiSpeed2M,
    Psram64hSpiSpeed8M,
    Psram64hSpiSpeed16M,
} Psram64hSpiSpeed;

typedef struct {
    Psram64hSpiSpeed speed;
    size_t dma_threshold;
    bool enable_external_power;
} Psram64hConfig;

typedef struct {
    bool active;
    Psram64hConfig config;
    uint32_t speed_hz;
    bool dma_used;
} Psram64h;

void psram64h_config_default(Psram64hConfig* config);
bool psram64h_begin(Psram64h* psram, const Psram64hConfig* config);
void psram64h_end(Psram64h* psram);

bool psram64h_reset(Psram64h* psram);
bool psram64h_read_id(Psram64h* psram, uint8_t id[8]);
bool psram64h_read(Psram64h* psram, uint32_t address, uint8_t* data, size_t size);
bool psram64h_write(Psram64h* psram, uint32_t address, const uint8_t* data, size_t size);
bool psram64h_read_u32(Psram64h* psram, uint32_t address, uint32_t* value);
bool psram64h_write_u32(Psram64h* psram, uint32_t address, uint32_t value);
