#include <math.h>
#include <stdbool.h>
#include <stdio.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/ledc.h"
#include "driver/pulse_cnt.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "oled_ssd1306.h"

static const char *TAG = "MEDIDOR_CAFE";

/* ======================== CONFIGURACION DE PINES (ESP32-C6) ============= */
/* Pines seguros y disponibles en todas las placas ESP32-C6 (DevKitC-1, SuperMini, etc.),
 * sin conflicto con flash interno, USB ni pines de arranque (strapping). */
#define OLED_SDA_GPIO        GPIO_NUM_6
#define OLED_SCL_GPIO        GPIO_NUM_7
#define PULSE_INPUT_GPIO     GPIO_NUM_2

/* ======================== CONFIGURACION DE MEDICION ===================== */
/* Para prueba con capacitor de 10 nF (~180 Hz): ventana de 1000 ms (1 s).
 * Mas adelante, con la camara capacitiva (varios kHz), cambia este valor a 10. */
#define MEASURE_WINDOW_MS    1000

/* Rango esperado para marcar "Oscilador OK" en la prueba con 10 nF (~180 Hz).
 * Con resistencias y capacitores comerciales (5%-10% tolerancia), el valor real
 * suele caer entre ~140 Hz y ~230 Hz. */
#define OSC_TEST_MIN_HZ      120.0
#define OSC_TEST_MAX_HZ      260.0

/* ======================== OSCILADOR DE PRUEBA INTERNO =================== */
/* Genera ~180 Hz en GPIO3 para probar el contador HOY sin tener el LMC555.
 * - Si NO conectas nada a GPIO3, no afecta en nada.
 * - Si pones un cable puente de GPIO3 -> GPIO2, veras ~180 Hz en la OLED.
 * - Cuando conectes el LMC555 real, quita ese puente (o pon esto en 0). */
#define ENABLE_TEST_OSC      1
#define TEST_OSC_GPIO        GPIO_NUM_3
#define TEST_OSC_FREQ_HZ     180

/* Limites del contador hardware PCNT (con acumulacion automatica de desbordes) */
#define PCNT_HIGH_LIMIT      30000
#define PCNT_LOW_LIMIT       -100

static void init_test_oscillator(void)
{
#if ENABLE_TEST_OSC
    ledc_timer_config_t timer_cfg = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = TEST_OSC_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer_cfg));

    ledc_channel_config_t chan_cfg = {
        .gpio_num = TEST_OSC_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .timer_sel = LEDC_TIMER_0,
        .duty = 512, // 50% ciclo util (onda cuadrada)
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&chan_cfg));
    ESP_LOGI(TAG, "Senal de prueba activa en GPIO%d (%d Hz). Puentea GPIO%d->GPIO%d para simular el 555.",
             TEST_OSC_GPIO, TEST_OSC_FREQ_HZ, TEST_OSC_GPIO, PULSE_INPUT_GPIO);
#endif
}

static pcnt_unit_handle_t init_pulse_counter(void)
{
    /* Pull-down interno (~45 kOhm) para que GPIO27 lea 0 Hz estable si esta desconectado,
     * sin afectar la senal del LMC555 que entra por resistencia serie de 1 kOhm. */
    gpio_config_t io_cfg = {
        .pin_bit_mask = (1ULL << PULSE_INPUT_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&io_cfg));

    pcnt_unit_config_t unit_cfg = {
        .low_limit = PCNT_LOW_LIMIT,
        .high_limit = PCNT_HIGH_LIMIT,
        .flags = {
            .accum_count = true, // Acumula automaticamente si supera 30000 pulsos
        },
    };
    pcnt_unit_handle_t pcnt_unit = NULL;
    ESP_ERROR_CHECK(pcnt_new_unit(&unit_cfg, &pcnt_unit));

    /* Filtro anti-ruido: ignora picos menores a 1 us (permite medir hasta ~500 kHz) */
    pcnt_glitch_filter_config_t filter_cfg = {
        .max_glitch_ns = 1000,
    };
    ESP_ERROR_CHECK(pcnt_unit_set_glitch_filter(pcnt_unit, &filter_cfg));

    pcnt_chan_config_t chan_cfg = {
        .edge_gpio_num = PULSE_INPUT_GPIO,
        .level_gpio_num = -1,
    };
    pcnt_channel_handle_t pcnt_chan = NULL;
    ESP_ERROR_CHECK(pcnt_new_channel(pcnt_unit, &chan_cfg, &pcnt_chan));

    /* Contar unicamente flancos de subida (rising edge) */
    ESP_ERROR_CHECK(pcnt_channel_set_edge_action(
        pcnt_chan,
        PCNT_CHANNEL_EDGE_ACTION_INCREASE,
        PCNT_CHANNEL_EDGE_ACTION_HOLD));

    /* Necesario para que accum_count sume cada vez que el contador llega al limite */
    ESP_ERROR_CHECK(pcnt_unit_add_watch_point(pcnt_unit, PCNT_HIGH_LIMIT));

    ESP_ERROR_CHECK(pcnt_unit_enable(pcnt_unit));
    ESP_ERROR_CHECK(pcnt_unit_clear_count(pcnt_unit));
    ESP_ERROR_CHECK(pcnt_unit_start(pcnt_unit));

    ESP_LOGI(TAG, "Contador hardware PCNT listo en GPIO%d (ventana: %d ms)",
             PULSE_INPUT_GPIO, MEASURE_WINDOW_MS);
    return pcnt_unit;
}

static void show_splash_screen(oled_t *oled)
{
    char addr_line[24];
    snprintf(addr_line, sizeof(addr_line), "OLED I2C: 0x%02X", oled->address);

    oled_clear(oled);
    oled_draw_str(oled, 8, 4, "MEDIDOR DE HUMEDAD");
    oled_draw_hline(oled, 0, 15, OLED_WIDTH);
    oled_draw_str(oled, 16, 24, "OLED GME12864 OK");
    oled_draw_str(oled, 16, 38, addr_line);
    oled_draw_str(oled, 16, 52, "Iniciando PCNT...");
    oled_update(oled);
}

static void show_measurement_screen(oled_t *oled, double freq_hz, int pulses)
{
    char big_freq[20];
    char detail_line[24];
    const char *status_text;

    if (freq_hz >= 1000.0) {
        snprintf(big_freq, sizeof(big_freq), "%.2f kHz", freq_hz / 1000.0);
    } else {
        snprintf(big_freq, sizeof(big_freq), "%.0f Hz", round(freq_hz));
    }

    snprintf(detail_line, sizeof(detail_line), "Frec: %.1f Hz", freq_hz);

    if (freq_hz < 1.0) {
        status_text = "Estado: Sin senal";
    } else if (freq_hz >= OSC_TEST_MIN_HZ && freq_hz <= OSC_TEST_MAX_HZ) {
        status_text = "Estado: Oscilador OK";
    } else {
        status_text = "Estado: Senal activa";
    }

    oled_clear(oled);
    oled_draw_str(oled, 16, 0, "MEDIDOR DE CAFE");
    oled_draw_hline(oled, 0, 10, OLED_WIDTH);
    oled_draw_str_2x(oled, 8, 17, big_freq);
    oled_draw_str(oled, 0, 41, detail_line);
    oled_draw_str(oled, 0, 53, status_text);

    esp_err_t err = oled_update(oled);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Error actualizando OLED (%s), pulsos=%d", esp_err_to_name(err), pulses);
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== Iniciando Medidor de Humedad de Cafe (ESP32-C6 / ESP-IDF) ===");

    /* 1. Inicializar bus I2C maestro (GPIO6 = SDA, GPIO7 = SCL en ESP32-C6) */
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = OLED_SDA_GPIO,
        .scl_io_num = OLED_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags = {
            .enable_internal_pullup = true,
        },
    };
    i2c_master_bus_handle_t i2c_bus = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &i2c_bus));

    /* 2. Escanear I2C e inicializar OLED GME12864-42 */
    uint8_t oled_addr = 0;
    oled_scan_i2c(i2c_bus, &oled_addr);

    oled_t oled;
    bool oled_ready = false;

    if (oled_addr == 0) {
        ESP_LOGW(TAG, "OLED no detectada en 0x3C ni 0x3D. Revisa las 4 conexiones.");
        ESP_LOGW(TAG, "El contador de pulsos seguira funcionando por Monitor Serial.");
    } else {
        esp_err_t err = oled_init(&oled, i2c_bus, oled_addr);
        if (err == ESP_OK) {
            oled_ready = true;
            ESP_LOGI(TAG, "OLED GME12864-42 lista en direccion 0x%02X", oled_addr);
            show_splash_screen(&oled);
            vTaskDelay(pdMS_TO_TICKS(2500));
        } else {
            ESP_LOGE(TAG, "Fallo inicializando OLED en 0x%02X: %s", oled_addr, esp_err_to_name(err));
        }
    }

    /* 3. Inicializar senal de prueba opcional (GPIO25) y contador PCNT (GPIO27) */
    init_test_oscillator();
    pcnt_unit_handle_t pcnt_unit = init_pulse_counter();

    /* 4. Bucle principal: contar pulsos en la ventana y actualizar OLED + Serial */
    while (true) {
        ESP_ERROR_CHECK(pcnt_unit_clear_count(pcnt_unit));
        int64_t t_start_us = esp_timer_get_time();

        vTaskDelay(pdMS_TO_TICKS(MEASURE_WINDOW_MS));

        int pulses = 0;
        ESP_ERROR_CHECK(pcnt_unit_get_count(pcnt_unit, &pulses));
        int64_t dt_us = esp_timer_get_time() - t_start_us;

        double freq_hz = (dt_us > 0) ? ((double)pulses * 1000000.0 / (double)dt_us) : 0.0;

        const char *estado_log = "Sin senal";
        if (freq_hz >= OSC_TEST_MIN_HZ && freq_hz <= OSC_TEST_MAX_HZ) {
            estado_log = "Oscilador OK";
        } else if (freq_hz >= 1.0) {
            estado_log = "Senal activa";
        }

        ESP_LOGI(TAG, "Frecuencia: %.1f Hz | Pulsos: %d en %.0f ms | Estado: %s",
                 freq_hz, pulses, (double)dt_us / 1000.0, estado_log);

        if (oled_ready) {
            show_measurement_screen(&oled, freq_hz, pulses);
        }
    }
}
