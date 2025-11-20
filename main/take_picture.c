/**
 * This example takes a picture every 5s and print its size on serial monitor.
 */

// =============================== SETUP ======================================

// 1. Board setup (Uncomment):
// #define BOARD_WROVER_KIT
// #define BOARD_ESP32CAM_AITHINKER
#define BOARD_ESP32S3_WROOM
// #define BOARD_ESP32S3_XIAO
// #define BOARD_ESP32S3_GOOUUU
// #define BOARD_ESP32S3_XIAO

#define NVS_NS "cam"
#define NVS_KEY "next_num"

/**
 * 2. Kconfig setup
 *
 * If you have a Kconfig file, copy the content from
 *  https://github.com/espressif/esp32-camera/blob/master/Kconfig into it.
 * In case you haven't, copy and paste this Kconfig file inside the src directory.
 * This Kconfig file has definitions that allows more control over the camera and
 * how it will be initialized.
 */

/**
 * 3. Enable PSRAM on sdkconfig:
 *
 * CONFIG_ESP32_SPIRAM_SUPPORT=y
 *
 * More info on
 * https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/kconfig.html#config-esp32-spiram-support
 */

// ================================ CODE ======================================

#include <esp_log.h>
#include <esp_system.h>
#include <nvs_flash.h>
#include "nvs.h"
#include <sys/param.h>
#include <string.h>

//=============
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <errno.h>

#include "esp_log.h"
// #include "esp_camera.h"

#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "led_strip.h"
//=============

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// support IDF 5.x
#ifndef portTICK_RATE_MS
#define portTICK_RATE_MS portTICK_PERIOD_MS
#endif

#include "esp_camera.h"

#define BOARD_WROVER_KIT 1

#include "camera_pinout.h"

static const char *TAG = "take_picture";

// fixed pins from your devkit
#define SD_CLK GPIO_NUM_39
#define SD_CMD GPIO_NUM_38
#define SD_D0 GPIO_NUM_40

#define PIN_BUTTON GPIO_NUM_0
#define PIN_WS GPIO_NUM_48

static sdmmc_card_t *card = NULL;
static bool sd_ready = false;
static int next_num = 0;

static led_strip_handle_t strip;

// ---------------- LED ------------------

static void ws_init(void)
{
    led_strip_config_t cfg = {
        .strip_gpio_num = PIN_WS,
        .max_leds = 1,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB};
    led_strip_rmt_config_t rmt = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000};
    ESP_ERROR_CHECK(led_strip_new_rmt_device(&cfg, &rmt, &strip));
}

static void ws_set(bool on)
{
    if (on)
        led_strip_set_pixel(strip, 0, 255, 255, 255);
    else
        led_strip_set_pixel(strip, 0, 0, 0, 0);
    led_strip_refresh(strip);
}

// -------------- SD MMC -----------------

static void load_counter_from_nvs(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    nvs_handle_t h;
    err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "nvs_open failed: %s", esp_err_to_name(err));
        return;
    }

    int32_t val = 0;
    err = nvs_get_i32(h, NVS_KEY, &val);
    if (err == ESP_ERR_NVS_NOT_FOUND)
    {
        val = 0;
    }
    else if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "nvs_get_i32 failed: %s", esp_err_to_name(err));
        nvs_close(h);
        return;
    }

    next_num = val;
    ESP_LOGI(TAG, "Loaded counter from NVS: %d", next_num);
    nvs_close(h);
}

static void save_counter_to_nvs(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "nvs_open (save) failed: %s", esp_err_to_name(err));
        return;
    }

    err = nvs_set_i32(h, NVS_KEY, next_num);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "nvs_set_i32 failed: %s", esp_err_to_name(err));
        nvs_close(h);
        return;
    }

    err = nvs_commit(h);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "nvs_commit failed: %s", esp_err_to_name(err));
    }
    nvs_close(h);
}

static void sd_mount_try(void)
{
    if (sd_ready)
        return;

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.flags = SDMMC_HOST_FLAG_1BIT; // important
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.width = 1;
    slot.clk = SD_CLK;
    slot.cmd = SD_CMD;
    slot.d0 = SD_D0;

    esp_vfs_fat_sdmmc_mount_config_t mnt = {
        .format_if_mount_failed = false,
        .max_files = 5,
        .allocation_unit_size = 16 * 1024,
        .disk_status_check_enable = true};

    ESP_LOGI(TAG, "Mounting SD...");
    esp_err_t err = esp_vfs_fat_sdmmc_mount("/sdcard", &host, &slot, &mnt, &card);
    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "SD mount failed: %s", esp_err_to_name(err));
        sd_ready = false;
        return;
    }

    sd_ready = true;
    ESP_LOGI(TAG, "SD OK, next=%d", next_num);
}
#if ESP_CAMERA_SUPPORTED
static camera_config_t camera_config = {
    .pin_pwdn = CAM_PIN_PWDN,
    .pin_reset = CAM_PIN_RESET,
    .pin_xclk = CAM_PIN_XCLK,
    .pin_sccb_sda = CAM_PIN_SIOD,
    .pin_sccb_scl = CAM_PIN_SIOC,

    .pin_d7 = CAM_PIN_D7,
    .pin_d6 = CAM_PIN_D6,
    .pin_d5 = CAM_PIN_D5,
    .pin_d4 = CAM_PIN_D4,
    .pin_d3 = CAM_PIN_D3,
    .pin_d2 = CAM_PIN_D2,
    .pin_d1 = CAM_PIN_D1,
    .pin_d0 = CAM_PIN_D0,
    .pin_vsync = CAM_PIN_VSYNC,
    .pin_href = CAM_PIN_HREF,
    .pin_pclk = CAM_PIN_PCLK,

    // XCLK 20MHz or 10MHz for OV2640 double FPS (Experimental)
    .xclk_freq_hz = 20000000,
    .ledc_timer = LEDC_TIMER_0,
    .ledc_channel = LEDC_CHANNEL_0,

    .pixel_format = PIXFORMAT_JPEG, // YUV422,GRAYSCALE,RGB565,JPEG
    .frame_size = FRAMESIZE_QXGA,   // QQVGA-UXGA, For ESP32, do not use sizes above QVGA when not JPEG. The performance of the ESP32-S series has improved a lot, but JPEG mode always gives better frame rates.
    .jpeg_quality = 6,              // 0-63, for OV series camera sensors, lower number means higher quality
    .fb_count = 1,                  // When jpeg mode is used, if fb_count more than one, the driver will work in continuous mode.
    .fb_location = CAMERA_FB_IN_PSRAM,
    .grab_mode = CAMERA_GRAB_WHEN_EMPTY, // CAMERA_GRAB_LATEST,
};
// FRAMESIZE	Resolutie	Geschikt voor OV3660
// QQVGA	    160×120	    ✔
// QVGA	        320×240	    ✔
// CIF	        352×288 	✔
// VGA	        640×480	    ✔
// SVGA	        800×600	    ✔
// XGA	        1024×768	✔
// SXGA	        1280×1024	✔
// UXGA	        1600×1200	✔
// QXGA	        2048×1536 (max)	✔ (topresolutie)
// ---------------- Save -------------------

static esp_err_t init_camera(void)
{
    // initialize the camera
    esp_err_t err = esp_camera_init(&camera_config);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Camera Init Failed");
        return err;
    }

    return ESP_OK;
}
#endif

static void save(camera_fb_t *fb)
{
    if (!sd_ready)
    {
        ESP_LOGW(TAG, "No SD → skip");
        return;
    }

    char path[64];
    snprintf(path, sizeof(path), "/sdcard/p%d.jpg", next_num);

    FILE *f = fopen(path, "wb");
    if (!f)
    {
        ESP_LOGE(TAG, "open %s failed: %s", path, strerror(errno));

        // === SD KAART LIJKT WEG / DRIVER STUK ===
        if (errno == ENODEV || errno == EIO)
        {
            ESP_LOGW(TAG, "SD card seems to be gone, unmounting + marking sd_ready = false");

            // LED rood als fout-indicator
            led_strip_set_pixel(strip, 0, 255, 0, 0);
            led_strip_refresh(strip);

            // netjes unmounten → host wordt gede-init, mount kan later weer
            if (card)
            {
                esp_vfs_fat_sdcard_unmount("/sdcard", card);
                card = NULL;
            }

            sd_ready = false;
        }

        return;
    }
    fwrite(fb->buf, fb->len, 1, f);
    fclose(f);

    ESP_LOGI(TAG, "Saved %s (%u bytes)", path, fb->len);

    // pas hier verhogen + opslaan
    next_num++;
    save_counter_to_nvs();
}

static void sd_wait_for_card(void)
{
    while (!sd_ready)
    {
        ESP_LOGW(TAG, "No SD card detected, waiting for card...");

        sd_mount_try();
        if (sd_ready)
        {
            ESP_LOGI(TAG, "SD card ready, continuing.");
            ws_set(false); // foutstatus-led uit
            break;
        }

        // wacht-blink
        ws_set(true);
        vTaskDelay(pdMS_TO_TICKS(150));
        ws_set(false);
        vTaskDelay(pdMS_TO_TICKS(850));
    }
}

// ----------------------------------------

static bool pressed(void)
{
    return gpio_get_level(PIN_BUTTON) == 0;
}

void app_main(void)
{
    load_counter_from_nvs();
    ws_init();

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << PIN_BUTTON,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = true};
    gpio_config(&io);

    ESP_ERROR_CHECK(init_camera());

    sd_mount_try();
    ESP_LOGI(TAG, "Ready.");

    while (1)
    {
        // if (!sd_ready) sd_mount_try();
        if (!sd_ready)
        {
            sd_wait_for_card();
        }

        if (pressed())
        {
            ws_set(true);
            vTaskDelay(pdMS_TO_TICKS(40));

            camera_fb_t *fb = esp_camera_fb_get();
            if (fb)
            {
                save(fb);
                esp_camera_fb_return(fb);
            }
            else
            {
                ESP_LOGW(TAG, "No frame from camera, skipping.");
            }
            ws_set(false);
            while (pressed())
                vTaskDelay(pdMS_TO_TICKS(20));
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
