#include <stdio.h>
#include <math.h>
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/pulse_cnt.h"
#include "driver/gpio.h"

#include "esp_timer.h"
#include "esp_task_wdt.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

// ============================================================
// PINES
// ============================================================
#define ENCODER_PHASE_A     21
#define ENCODER_PHASE_B     20
#define BUTTON_GPIO          4

// ============================================================
// MUESTREO
// ============================================================
#define SAMPLE_INTERVAL_MS   10
#define DEBOUNCE_MS          50

// ============================================================
// PCNT
// ============================================================
#define PCNT_HIGH_LIMIT      30000
#define PCNT_LOW_LIMIT      -30000
#define GLITCH_FILTER_NS     1000

// ============================================================
// SISTEMA MECÁNICO Y FILTRO DE VELOCIDAD
// ============================================================
#define PITCH_RADIUS_M       0.01305
#define COUNTS_PER_REV       408.0
#define VELOCITY_ALPHA       0.20   // Filtro exponencial (0-1): mas alto = menos filtrado

// ============================================================
// VARIABLES
// ============================================================
static pcnt_unit_handle_t pcnt_unit = NULL;
static volatile bool reset_requested = false;
static volatile int64_t last_button_time = 0;

// ============================================================
// INTERRUPCIÓN DEL BOTÓN
// ============================================================
static void IRAM_ATTR button_isr_handler(void *arg)
{
    int64_t current_time = esp_timer_get_time() / 1000;
    if ((current_time - last_button_time) > DEBOUNCE_MS)
    {
        reset_requested = true;
        last_button_time = current_time;
    }
}

static void init_button_interrupt(void)
{
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE
    };

    gpio_config(&io_conf);
    gpio_install_isr_service(0);
    gpio_isr_handler_add(BUTTON_GPIO, button_isr_handler, NULL);
}

// ============================================================
// INICIALIZACIÓN DEL ENCODER
// ============================================================
static void init_encoder_pcnt(void)
{
    gpio_set_pull_mode(ENCODER_PHASE_A, GPIO_PULLUP_ONLY);
    gpio_set_pull_mode(ENCODER_PHASE_B, GPIO_PULLUP_ONLY);

    pcnt_unit_config_t unit_config = {
        .high_limit = PCNT_HIGH_LIMIT,
        .low_limit = PCNT_LOW_LIMIT
    };
    pcnt_new_unit(&unit_config, &pcnt_unit);

    pcnt_glitch_filter_config_t filter_config = {
        .max_glitch_ns = GLITCH_FILTER_NS
    };
    pcnt_unit_set_glitch_filter(pcnt_unit, &filter_config);

    // Canal A
    pcnt_chan_config_t channel_a_config = {
        .edge_gpio_num = ENCODER_PHASE_A,
        .level_gpio_num = ENCODER_PHASE_B
    };
    pcnt_channel_handle_t channel_a = NULL;
    pcnt_new_channel(pcnt_unit, &channel_a_config, &channel_a);

    pcnt_channel_set_edge_action(channel_a, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_DECREASE);
    pcnt_channel_set_level_action(channel_a, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);

    // Canal B
    pcnt_chan_config_t channel_b_config = {
        .edge_gpio_num = ENCODER_PHASE_B,
        .level_gpio_num = ENCODER_PHASE_A
    };
    pcnt_channel_handle_t channel_b = NULL;
    pcnt_new_channel(pcnt_unit, &channel_b_config, &channel_b);

    pcnt_channel_set_edge_action(channel_b, PCNT_CHANNEL_EDGE_ACTION_DECREASE, PCNT_CHANNEL_EDGE_ACTION_INCREASE);
    pcnt_channel_set_level_action(channel_b, PCNT_CHANNEL_LEVEL_ACTION_KEEP, PCNT_CHANNEL_LEVEL_ACTION_INVERSE);

    pcnt_unit_enable(pcnt_unit);
    pcnt_unit_clear_count(pcnt_unit);
    pcnt_unit_start(pcnt_unit);
}

// ============================================================
// PROGRAMA PRINCIPAL
// ============================================================
void app_main(void)
{
    esp_task_wdt_deinit();

    init_encoder_pcnt();
    init_button_interrupt();

    printf("\n=============================================\n");
    printf("       MEDICION ENCODER INICIADA\n");
    printf("=============================================\n\n");

    // Encabezado: Tiempo, Pulsos, Posicion X y Velocidad Angular
    printf("Tiempo_ms,Pulsos,X_m,Omega_rad_s\n");

    int pulse_count = 0;
    int pulse_count_prev = 0;
    uint32_t sample_index = 0;

    double omega_filtered = 0.0;

    TickType_t last_wake_time = xTaskGetTickCount();

    while (1)
    {
        // RESET
        if (reset_requested)
        {
            reset_requested = false;
            pcnt_unit_stop(pcnt_unit);
            pcnt_unit_clear_count(pcnt_unit);
            pcnt_unit_start(pcnt_unit);

            pulse_count = 0;
            pulse_count_prev = 0;
            sample_index = 0;
            omega_filtered = 0.0;

            printf("\n>>> CERO REINICIADO <<<\n\n");
        }

        // LEER CONTADOR
        pcnt_unit_get_count(pcnt_unit, &pulse_count);

        // CÁLCULO DE POSICIÓN
        double theta = (2.0 * M_PI * (double)pulse_count) / COUNTS_PER_REV;
        double x_lineal = PITCH_RADIUS_M * theta;

        // CÁLCULO DE VELOCIDAD ANGULAR (delta de pulsos / delta de tiempo)
        int delta_pulses = pulse_count - pulse_count_prev;
        double dt_s = SAMPLE_INTERVAL_MS / 1000.0;
        double omega_raw = (2.0 * M_PI * (double)delta_pulses) / (COUNTS_PER_REV * dt_s); // rad/s

        // Filtro exponencial (EMA) para suavizar el ruido de la derivada
        omega_filtered = VELOCITY_ALPHA * omega_raw + (1.0 - VELOCITY_ALPHA) * omega_filtered;

        pulse_count_prev = pulse_count;

        // IMPRESIÓN
        printf("%lu,%d,%.6f,%.6f\n",
            (unsigned long)(sample_index * SAMPLE_INTERVAL_MS),
            pulse_count,
            x_lineal,
            omega_filtered
        );

        sample_index++;

        vTaskDelayUntil(&last_wake_time, pdMS_TO_TICKS(SAMPLE_INTERVAL_MS));
    }
}