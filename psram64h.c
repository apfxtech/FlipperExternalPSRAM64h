#include "psram64h.h"

#include <furi.h>
#include <furi_hal.h>
#include <furi_hal_gpio.h>
#include <furi_hal_power.h>
#include <furi_hal_resources.h>
#include <furi_hal_spi.h>
#include <string.h>

#define PSRAM64H_CMD_READ       (0x03U)
#define PSRAM64H_CMD_WRITE      (0x02U)
#define PSRAM64H_CMD_READ_ID    (0x9FU)
#define PSRAM64H_CMD_RESET_EN   (0x66U)
#define PSRAM64H_CMD_RESET      (0x99U)
#define PSRAM64H_SPI_TIMEOUT_MS (1000U)

static const LL_SPI_InitTypeDef* psram64h_spi_preset = &furi_hal_spi_preset_1edge_low_8m;

static void psram64h_spi_handle_callback(
    const FuriHalSpiBusHandle* handle,
    FuriHalSpiBusHandleEvent event) {
    if(event == FuriHalSpiBusHandleEventInit) {
        furi_hal_gpio_write(handle->cs, true);
        furi_hal_gpio_init(handle->cs, GpioModeOutputPushPull, GpioPullUp, GpioSpeedVeryHigh);
    } else if(event == FuriHalSpiBusHandleEventDeinit) {
        furi_hal_gpio_write(handle->cs, true);
        furi_hal_gpio_init(handle->cs, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
    } else if(event == FuriHalSpiBusHandleEventActivate) {
        LL_SPI_Init(handle->bus->spi, (LL_SPI_InitTypeDef*)psram64h_spi_preset);
        LL_SPI_SetRxFIFOThreshold(handle->bus->spi, LL_SPI_RX_FIFO_TH_QUARTER);
        LL_SPI_Enable(handle->bus->spi);

        furi_hal_gpio_init_ex(
            handle->miso,
            GpioModeAltFunctionPushPull,
            GpioPullDown,
            GpioSpeedVeryHigh,
            GpioAltFn5SPI1);
        furi_hal_gpio_init_ex(
            handle->mosi,
            GpioModeAltFunctionPushPull,
            GpioPullDown,
            GpioSpeedVeryHigh,
            GpioAltFn5SPI1);
        furi_hal_gpio_init_ex(
            handle->sck,
            GpioModeAltFunctionPushPull,
            GpioPullDown,
            GpioSpeedVeryHigh,
            GpioAltFn5SPI1);

        furi_hal_gpio_write(handle->cs, true);
    } else if(event == FuriHalSpiBusHandleEventDeactivate) {
        furi_hal_gpio_write(handle->cs, true);
        furi_hal_gpio_init(handle->miso, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
        furi_hal_gpio_init(handle->mosi, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
        furi_hal_gpio_init(handle->sck, GpioModeAnalog, GpioPullNo, GpioSpeedLow);
        LL_SPI_Disable(handle->bus->spi);
    }
}

static const FuriHalSpiBusHandle psram64h_spi_handle = {
    .bus = &furi_hal_spi_bus_r,
    .callback = psram64h_spi_handle_callback,
    .miso = &gpio_ext_pa6,
    .mosi = &gpio_ext_pa7,
    .sck = &gpio_ext_pb3,
    .cs = &gpio_ext_pa4,
};

static void psram64h_select(void) {
    furi_hal_gpio_write(psram64h_spi_handle.cs, false);
}

static void psram64h_unselect(void) {
    furi_hal_gpio_write(psram64h_spi_handle.cs, true);
}

static bool psram64h_transfer_write(Psram64h* psram, const uint8_t* data, size_t size) {
    if(size >= psram->config.dma_threshold) {
        psram->dma_used = true;
        return furi_hal_spi_bus_trx_dma(
            &psram64h_spi_handle, (uint8_t*)data, NULL, size, PSRAM64H_SPI_TIMEOUT_MS);
    } else {
        return furi_hal_spi_bus_tx(&psram64h_spi_handle, data, size, PSRAM64H_SPI_TIMEOUT_MS);
    }
}

static bool psram64h_transfer_read(Psram64h* psram, uint8_t* data, size_t size) {
    if(size >= psram->config.dma_threshold) {
        psram->dma_used = true;
        return furi_hal_spi_bus_trx_dma(
            &psram64h_spi_handle, NULL, data, size, PSRAM64H_SPI_TIMEOUT_MS);
    } else {
        return furi_hal_spi_bus_trx(&psram64h_spi_handle, NULL, data, size, PSRAM64H_SPI_TIMEOUT_MS);
    }
}

static bool psram64h_command(Psram64h* psram, uint8_t command) {
    furi_assert(psram && psram->active);

    psram64h_select();
    const bool ok = psram64h_transfer_write(psram, &command, sizeof(command));
    psram64h_unselect();
    return ok;
}

void psram64h_config_default(Psram64hConfig* config) {
    furi_assert(config);
    config->speed = Psram64hSpiSpeed8M;
    config->dma_threshold = 128;
    config->enable_external_power = true;
}

bool psram64h_begin(Psram64h* psram, const Psram64hConfig* config) {
    furi_assert(psram);

    Psram64hConfig local_config;
    if(config) {
        local_config = *config;
    } else {
        psram64h_config_default(&local_config);
    }

    memset(psram, 0, sizeof(Psram64h));
    psram->config = local_config;
    if(psram->config.dma_threshold == 0) psram->config.dma_threshold = SIZE_MAX;

    if(psram->config.speed == Psram64hSpiSpeed2M) {
        psram64h_spi_preset = &furi_hal_spi_preset_1edge_low_2m;
        psram->speed_hz = 2000000UL;
    } else if(psram->config.speed == Psram64hSpiSpeed16M) {
        psram64h_spi_preset = &furi_hal_spi_preset_1edge_low_16m;
        psram->speed_hz = 16000000UL;
    } else {
        psram64h_spi_preset = &furi_hal_spi_preset_1edge_low_8m;
        psram->speed_hz = 8000000UL;
    }

    if(psram->config.enable_external_power) {
        furi_hal_power_enable_external_3_3v();
        furi_delay_ms(10);
    }

    furi_hal_spi_bus_handle_init(&psram64h_spi_handle);
    furi_hal_spi_acquire(&psram64h_spi_handle);
    psram->active = true;

    return true;
}

void psram64h_end(Psram64h* psram) {
    if(!psram || !psram->active) return;

    psram64h_unselect();
    furi_hal_spi_release(&psram64h_spi_handle);
    furi_hal_spi_bus_handle_deinit(&psram64h_spi_handle);

    if(psram->config.enable_external_power) {
        furi_hal_power_disable_external_3_3v();
    }

    psram->active = false;
}

bool psram64h_reset(Psram64h* psram) {
    if(!psram64h_command(psram, PSRAM64H_CMD_RESET_EN)) return false;
    if(!psram64h_command(psram, PSRAM64H_CMD_RESET)) return false;
    furi_delay_ms(2);
    return true;
}

bool psram64h_read_id(Psram64h* psram, uint8_t id[8]) {
    furi_assert(psram && psram->active);
    furi_assert(id);

    uint8_t command[4] = {PSRAM64H_CMD_READ_ID, 0x00, 0x00, 0x00};
    psram64h_select();
    bool ok = psram64h_transfer_write(psram, command, sizeof(command));
    if(ok) ok = psram64h_transfer_read(psram, id, 8);
    psram64h_unselect();

    return ok;
}

bool psram64h_write(Psram64h* psram, uint32_t address, const uint8_t* data, size_t size) {
    furi_assert(psram && psram->active);
    furi_assert(data);
    furi_assert(size > 0);

    uint8_t command[4] = {
        PSRAM64H_CMD_WRITE,
        (uint8_t)(address >> 16),
        (uint8_t)(address >> 8),
        (uint8_t)address,
    };

    psram64h_select();
    bool ok = psram64h_transfer_write(psram, command, sizeof(command));
    if(ok) ok = psram64h_transfer_write(psram, data, size);
    psram64h_unselect();

    return ok;
}

bool psram64h_read(Psram64h* psram, uint32_t address, uint8_t* data, size_t size) {
    furi_assert(psram && psram->active);
    furi_assert(data);
    furi_assert(size > 0);

    uint8_t command[4] = {
        PSRAM64H_CMD_READ,
        (uint8_t)(address >> 16),
        (uint8_t)(address >> 8),
        (uint8_t)address,
    };

    psram64h_select();
    bool ok = psram64h_transfer_write(psram, command, sizeof(command));
    if(ok) ok = psram64h_transfer_read(psram, data, size);
    psram64h_unselect();

    return ok;
}

bool psram64h_write_u32(Psram64h* psram, uint32_t address, uint32_t value) {
    const uint8_t data[4] = {
        (uint8_t)value,
        (uint8_t)(value >> 8),
        (uint8_t)(value >> 16),
        (uint8_t)(value >> 24),
    };

    return psram64h_write(psram, address, data, sizeof(data));
}

bool psram64h_read_u32(Psram64h* psram, uint32_t address, uint32_t* value) {
    furi_assert(value);

    uint8_t data[4] = {0};
    if(!psram64h_read(psram, address, data, sizeof(data))) return false;

    *value = ((uint32_t)data[0]) | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) |
             ((uint32_t)data[3] << 24);
    return true;
}
