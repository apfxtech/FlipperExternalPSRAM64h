#include "psram64h_test.h"

#include <api_lock.h>
#include <furi.h>
#include <gui/gui.h>
#include <gui/modules/text_box.h>
#include <gui/view_holder.h>
#include <stdio.h>
#include <string.h>

#define RAM_APP_TEXT_SIZE (1024U)

typedef struct {
    char text[RAM_APP_TEXT_SIZE];
    size_t length;
} RamAppText;

static void ram_app_back_callback(void* context) {
    FuriApiLock exit_lock = context;
    api_lock_unlock(exit_lock);
}

static void ram_app_append(RamAppText* text, const char* format, ...) {
    if(text->length >= sizeof(text->text)) return;

    va_list args;
    va_start(args, format);
    const int written = vsnprintf(
        &text->text[text->length], sizeof(text->text) - text->length, format, args);
    va_end(args);

    if(written > 0) {
        const size_t available = sizeof(text->text) - text->length;
        text->length += ((size_t)written < available) ? (size_t)written : (available - 1U);
    }
}

static void ram_app_format_result(RamAppText* text, const Psram64hTestResult* result) {
    memset(text, 0, sizeof(RamAppText));

    ram_app_append(text, "PSRAM64H Test\n\n");

    if(result->ok) {
        ram_app_append(text, "Status: PASS\n\n");
        ram_app_append(
            text,
            "ID: %02X %02X %02X %02X\n"
            "    %02X %02X %02X %02X\n",
            result->id[0],
            result->id[1],
            result->id[2],
            result->id[3],
            result->id[4],
            result->id[5],
            result->id[6],
            result->id[7]);
        ram_app_append(text, "Size: %lu KiB\n", (uint32_t)(result->size / 1024U));
        ram_app_append(text, "Test: %lu KiB\n\n", (uint32_t)(result->tested_size / 1024U));
        ram_app_append(text, "SPI: %lu MHz\n", result->speed_hz / 1000000UL);
        ram_app_append(text, "DMA: %s\n", result->dma_used ? "yes" : "no");
        ram_app_append(text, "Write: %lu KiB/s\n", result->write_kib_s);
        ram_app_append(text, "Read:  %lu KiB/s\n", result->read_kib_s);
        ram_app_append(
            text,
            "Random read:\n%lu.%02lu us\n",
            result->avg_read_us_x100 / 100UL,
            result->avg_read_us_x100 % 100UL);
        ram_app_append(text, "Checksum: 0x%08lX\n\n", result->checksum);
        ram_app_append(
            text,
            "Checked:\n"
            "- SPI reset/read ID\n"
            "- walking data\n"
            "- address range\n"
            "- 0/1/AA/55 patterns\n"
            "- PRBS write/read\n"
            "- SPI speed\n");
    } else {
        ram_app_append(text, "Status: FAIL\n");
        ram_app_append(text, "Step: %s\n", result->failed_step);
        ram_app_append(text, "Offset: 0x%08lX\n", result->first_error_offset);
        ram_app_append(text, "Expected: 0x%08lX\n", result->expected);
        ram_app_append(text, "Actual:   0x%08lX\n\n", result->actual);
        ram_app_append(
            text,
            "ID: %02X %02X %02X %02X\n"
            "    %02X %02X %02X %02X\n\n",
            result->id[0],
            result->id[1],
            result->id[2],
            result->id[3],
            result->id[4],
            result->id[5],
            result->id[6],
            result->id[7]);
        ram_app_append(text, "SPI: %lu MHz\n", result->speed_hz / 1000000UL);
        ram_app_append(text, "DMA: %s\n\n", result->dma_used ? "yes" : "no");
        ram_app_append(text, "Pins: PA7 MOSI\nPA6 MISO\nPB3 SCK\nPA4 CS\n");
    }

    ram_app_append(text, "\nBack: exit");
}

int32_t psram64h_test_app(void* arg) {
    UNUSED(arg);

    RamAppText* text = malloc(sizeof(RamAppText));
    Psram64hTestResult* result = malloc(sizeof(Psram64hTestResult));
    furi_check(text);
    furi_check(result);

    Gui* gui = furi_record_open(RECORD_GUI);
    TextBox* text_box = text_box_alloc();

    ViewHolder* view_holder = view_holder_alloc();
    view_holder_attach_to_gui(view_holder, gui);
    view_holder_set_view(view_holder, text_box_get_view(text_box));

    FuriApiLock exit_lock = api_lock_alloc_locked();
    view_holder_set_back_callback(view_holder, ram_app_back_callback, exit_lock);

    memset(text, 0, sizeof(RamAppText));
    ram_app_append(
        text,
        "PSRAM64H Test\n\n"
        "Status: RUNNING\n"
        "Pins:\n"
        "PA7 MOSI\n"
        "PA6 MISO\n"
        "PB3 SCK\n"
        "PA4 CS\n\n"
        "Please wait...");
    text_box_set_text(text_box, text->text);

    furi_delay_ms(100);

    psram64h_test_run(result);
    ram_app_format_result(text, result);
    text_box_set_text(text_box, text->text);

    api_lock_wait_unlock_and_free(exit_lock);

    view_holder_set_view(view_holder, NULL);
    view_holder_free(view_holder);
    text_box_free(text_box);
    furi_record_close(RECORD_GUI);
    free(result);
    free(text);

    return 0;
}
