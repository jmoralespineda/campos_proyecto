#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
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

#include "modelo_capacitancia.h"
#include "oled_ssd1306.h"

static const char *TAG = "MEDIDOR_CAFE";

/* CONSERVA los GPIO de campos-main. Verificar el pinout de la tarjeta C6. */
#define OLED_SDA_GPIO         GPIO_NUM_6
#define OLED_SCL_GPIO         GPIO_NUM_7
#define PULSE_INPUT_GPIO      GPIO_NUM_2
#define TEST_OSC_GPIO         GPIO_NUM_3
#define TEST_OSC_FREQ_HZ      180

/* UNICO ajuste para cambiar de etapa:
 * 0: prueba generada por GPIO3; puente GPIO3 -> GPIO2 (1 s).
 * 1: LMC555 real con capacitor 10 nF; entrada GPIO2 (1 s).
 * 2: LMC555 real con camara 20..200 pF (10 ventanas de 10 ms).
 * Nunca conectar el LMC555 a GPIO3 ni dejar el puente en modo 1 o 2.
 */
#define MODO_OPERACION        0

#if MODO_OPERACION == 0
#  define ENABLE_TEST_OSC     1
#  define NUM_VENTANAS       1
#  define VENTANA_MS         1000
#elif MODO_OPERACION == 1
#  define ENABLE_TEST_OSC     0
#  define NUM_VENTANAS       1
#  define VENTANA_MS         1000
#elif MODO_OPERACION == 2
#  define ENABLE_TEST_OSC     0
#  define NUM_VENTANAS       10
#  define VENTANA_MS         10
#else
#  error "MODO_OPERACION debe valer 0, 1 o 2"
#endif

/* Acumulacion de overflow del PCNT; no representa el limite de 1000 pulsos. */
#define PCNT_HIGH_LIMIT       30000
#define PCNT_LOW_LIMIT        -100

/* Datos de una ronda (en modo 2, 10 lecturas acumulativas sin reset). */
typedef struct {
    int cuenta_por_ventana[NUM_VENTANAS];
    int64_t duracion_por_ventana_us[NUM_VENTANAS];
    int total_pulsos;
    int64_t tiempo_total_us;
    bool tiempos_irregulares;
} medicion_t;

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
        .duty = 512,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&chan_cfg));
    ESP_LOGI(TAG, "PRUEBA INTERNA: GPIO%d -> GPIO%d, %d Hz",
             TEST_OSC_GPIO, PULSE_INPUT_GPIO, TEST_OSC_FREQ_HZ);
#else
    ESP_LOGI(TAG, "Generador interno APAGADO: entrada externa en GPIO%d",
             PULSE_INPUT_GPIO);
#endif
}

static pcnt_unit_handle_t init_pulse_counter(void)
{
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
        .flags = { .accum_count = true },
    };
    pcnt_unit_handle_t unit = NULL;
    ESP_ERROR_CHECK(pcnt_new_unit(&unit_cfg, &unit));

    pcnt_glitch_filter_config_t filter_cfg = {
        .max_glitch_ns = 1000, /* rechazar pulsos mas cortos que 1 us */
    };
    ESP_ERROR_CHECK(pcnt_unit_set_glitch_filter(unit, &filter_cfg));

    pcnt_chan_config_t chan_cfg = {
        .edge_gpio_num = PULSE_INPUT_GPIO,
        .level_gpio_num = -1,
    };
    pcnt_channel_handle_t channel = NULL;
    ESP_ERROR_CHECK(pcnt_new_channel(unit, &chan_cfg, &channel));
    ESP_ERROR_CHECK(pcnt_channel_set_edge_action(
        channel, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_HOLD));
    ESP_ERROR_CHECK(pcnt_unit_add_watch_point(unit, PCNT_HIGH_LIMIT));
    ESP_ERROR_CHECK(pcnt_unit_enable(unit));
    ESP_ERROR_CHECK(pcnt_unit_clear_count(unit));

    ESP_LOGI(TAG, "PCNT listo GPIO%d: %d ventanas de %d ms",
             PULSE_INPUT_GPIO, NUM_VENTANAS, VENTANA_MS);
    return unit;
}

/* Entre dos ventanas PCNT sigue contando; solo se limpia UNA vez por ronda.
 * Se toma el tiempo real, no se supone que el retardo dure exactamente 10 ms.
 * PCNT no depende de una interrupcion por pulso. */
static medicion_t medir_ronda(pcnt_unit_handle_t unit)
{
    medicion_t m = {0};
    int cuenta_previa = 0;
    int64_t instante_previo = 0;

    TickType_t ultimo_despertar = xTaskGetTickCount();
    TickType_t intervalo_ticks = pdMS_TO_TICKS(VENTANA_MS);
    if (intervalo_ticks < 1) {
        intervalo_ticks = 1;
    }
    /* Alinear el arranque al tick cuando hay ventanas cortas. */
#if NUM_VENTANAS > 1
    xTaskDelayUntil(&ultimo_despertar, intervalo_ticks);
#endif
    ESP_ERROR_CHECK(pcnt_unit_clear_count(unit));
    ESP_ERROR_CHECK(pcnt_unit_start(unit));
    int64_t inicio_us = esp_timer_get_time();
    instante_previo = inicio_us;

    for (int i = 0; i < NUM_VENTANAS; ++i) {
        xTaskDelayUntil(&ultimo_despertar, intervalo_ticks);
        int acumulado = 0;
        ESP_ERROR_CHECK(pcnt_unit_get_count(unit, &acumulado));
        int64_t instante_us = esp_timer_get_time();
        int delta = acumulado - cuenta_previa;
        int64_t dt = instante_us - instante_previo;

        m.cuenta_por_ventana[i] = delta;
        m.duracion_por_ventana_us[i] = dt;
        if (dt <= 0 || delta < 0 ||
            dt > (int64_t)VENTANA_MS * 1500 ||
            dt < (int64_t)VENTANA_MS * 500) {
            m.tiempos_irregulares = true;
        }
        cuenta_previa = acumulado;
        instante_previo = instante_us;
    }
    ESP_ERROR_CHECK(pcnt_unit_stop(unit));

    m.total_pulsos = cuenta_previa;
    m.tiempo_total_us = instante_previo - inicio_us;
    return m;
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

static void show_measurement_screen(oled_t *oled, double freq_hz,
                                    double ceq_pf, bool irregular)
{
    char big_freq[20];
    char detail_line[24];

    if (!isfinite(freq_hz)) {
        snprintf(big_freq, sizeof(big_freq), "-- Hz");
    } else if (freq_hz >= 1000.0) {
        snprintf(big_freq, sizeof(big_freq), "%.2f kHz", freq_hz / 1000.0);
    } else {
        snprintf(big_freq, sizeof(big_freq), "%.0f Hz", round(freq_hz));
    }

#if MODO_OPERACION == 0
    snprintf(detail_line, sizeof(detail_line), "TEST: SOLO FRECUENCIA");
#elif MODO_OPERACION == 1
    if (isfinite(ceq_pf)) {
        snprintf(detail_line, sizeof(detail_line), "Ceq: %.2f nF", ceq_pf / 1000.0);
    } else {
        snprintf(detail_line, sizeof(detail_line), "Ceq: sin senal");
    }
#else
    if (isfinite(ceq_pf) && ceq_pf < 1000.0) {
        snprintf(detail_line, sizeof(detail_line), "Ceq: %.2f pF", ceq_pf);
    } else {
        snprintf(detail_line, sizeof(detail_line), "Ceq: sin lectura");
    }
#endif

    oled_clear(oled);
    oled_draw_str(oled, 16, 0, "MEDIDOR DE CAFE");
    oled_draw_hline(oled, 0, 10, OLED_WIDTH);
    oled_draw_str_2x(oled, 8, 17, big_freq);
    oled_draw_str(oled, 0, 41, detail_line);
    oled_draw_str(oled, 0, 53,
                  irregular ? "REVISAR TIEMPOS" : "H: SIN CALIBRAR");

    esp_err_t err = oled_update(oled);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "OLED error: %s", esp_err_to_name(err));
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "Inicio medidor cafe - ESP32-C6 / ESP-IDF; modo=%d", MODO_OPERACION);

    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = OLED_SDA_GPIO,
        .scl_io_num = OLED_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags = { .enable_internal_pullup = true },
    };
    i2c_master_bus_handle_t i2c_bus = NULL;
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &i2c_bus));

    uint8_t oled_addr = 0;
    oled_scan_i2c(i2c_bus, &oled_addr);
    oled_t oled;
    bool oled_ready = false;
    if (oled_addr == 0) {
        ESP_LOGW(TAG, "OLED no encontrada: revisar SDA, SCL, VCC, GND.");
        ESP_LOGW(TAG, "Se mantienen las mediciones por Monitor Serial.");
    } else {
        esp_err_t err = oled_init(&oled, i2c_bus, oled_addr);
        if (err == ESP_OK) {
            oled_ready = true;
            show_splash_screen(&oled);
            vTaskDelay(pdMS_TO_TICKS(2500));
        } else {
            ESP_LOGE(TAG, "Error OLED: %s", esp_err_to_name(err));
        }
    }

    init_test_oscillator();
    pcnt_unit_handle_t pcnt = init_pulse_counter();

    while (true) {
        medicion_t m = medir_ronda(pcnt);
        double freq_hz = cafe_frecuencia_hz((uint32_t)m.total_pulsos,
                                             m.tiempo_total_us);
        double ceq_pf = cafe_capacitancia_equivalente_pf(freq_hz);

#if MODO_OPERACION == 0
        ESP_LOGI(TAG, "TEST interno: pulso=%d tiempo=%.3f ms frecuencia=%.2f Hz",
                 m.total_pulsos, m.tiempo_total_us / 1000.0, freq_hz);
#else
        ESP_LOGI(TAG, "Pulsos=%d tiempo=%.3f ms f=%.2f Hz Ceq_ideal=%.3f pF H=NO_CALIBRADA",
                 m.total_pulsos, m.tiempo_total_us / 1000.0,
                 freq_hz, ceq_pf);
#endif
#if MODO_OPERACION == 2
        /* Una sola linea por ronda facilita comparar los 10 conteos. */
        char ventanas_txt[128] = {0};
        size_t pos = 0;
        for (int i = 0; i < NUM_VENTANAS; ++i) {
            int n = snprintf(ventanas_txt + pos, sizeof(ventanas_txt) - pos,
                             "%s%d", (i == 0 ? "" : ","),
                             m.cuenta_por_ventana[i]);
            if (n < 0 || (size_t)n >= sizeof(ventanas_txt) - pos) {
                break;
            }
            pos += (size_t)n;
        }
        ESP_LOGI(TAG, "Conteos de 10 ventanas: [%s]", ventanas_txt);
#endif
        if (m.tiempos_irregulares) {
            ESP_LOGW(TAG, "Ventanas irregulares: revisar carga/planificacion del sistema");
        }
        if (oled_ready) {
            show_measurement_screen(&oled, freq_hz, ceq_pf,
                                    m.tiempos_irregulares);
        }
    }
}
