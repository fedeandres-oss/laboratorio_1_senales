#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "driver/adc.h"
#include "driver/dac.h"
#include "driver/ledc.h"

// Pines de Hardware
#define ADC_CHANNEL      ADC1_CHANNEL_6 // GPIO34 en ESP32
#define DAC_CHANNEL      DAC_CHANNEL_1 // GPIO25 en ESP32
#define PWM_OUTPUT_IO    GPIO_NUM_18   // Salida PWM hacia el filtro

// Configuración de Tiempos y PWM
#define SAMPLE_PERIOD_US 500          // fs = 2 kHz (500 us)
#define PWM_FREQ_HZ      40000         // fpwm = 40 kHz (> 2 kHz)
#define PWM_MODE         LEDC_LOW_SPEED_MODE
#define PWM_TIMER        LEDC_TIMER_0
#define PWM_CHANNEL      LEDC_CHANNEL_0
#define PWM_DUTY_RES     LEDC_TIMER_10_BIT // 0 a 1023

static uint32_t adc_val = 0;
static uint32_t dac_val = 0;
static uint32_t pwm_duty = 0;
static float voltage = 0.0f; // Variable para almacenar el voltaje convertido

// Función para mapear la lectura del ADC (12 bits: 0-4095) al rango de PWM (1% a 99%)
static inline uint32_t map_adc_to_pwm(uint32_t val) {
    const uint32_t duty_min = 10;
    const uint32_t duty_max = 1013;
    return duty_min + ((val * (duty_max - duty_min)) / 4095);
}

// Callback de la interrupción del temporizador (Interrupción por Timer)
static void IRAM_ATTR timer_callback(void* arg) {
    // 1. Lectura del ADC
    adc_val = adc1_get_raw(ADC_CHANNEL);

    // Conversión a Voltios (0V - 3.3V)
    voltage = ((float)adc_val * 3.3f) / 4095.0f;

    // 2. Reconstrucción con DAC (8 bits: 0-255)
    dac_val = adc_val >> 4; // Mapeo de 12 bits a 8 bits
    dac_output_voltage(DAC_CHANNEL, dac_val);

    // 3. Reconstrucción con PWM
    pwm_duty = map_adc_to_pwm(adc_val);
    ledc_set_duty(PWM_MODE, PWM_CHANNEL, pwm_duty);
    ledc_update_duty(PWM_MODE, PWM_CHANNEL);
}

void app_main(void) {
    // --- Configuración del ADC (12 bits, atenuación 11dB para 0 - 3.3V) ---
    adc1_config_width(ADC_WIDTH_BIT_12);
    adc1_config_channel_atten(ADC_CHANNEL, ADC_ATTEN_DB_11);

    // --- Configuración del DAC (GPIO25) ---
    dac_output_enable(DAC_CHANNEL);

    // --- Configuración del Módulo PWM (LEDC) ---
    ledc_timer_config_t timer_conf = {
        .speed_mode      = PWM_MODE,
        .duty_resolution = PWM_DUTY_RES,
        .timer_num       = PWM_TIMER,
        .freq_hz         = PWM_FREQ_HZ,
        .clk_cfg         = LEDC_AUTO_CLK
    };
    ledc_timer_config(&timer_conf);

    ledc_channel_config_t channel_conf = {
        .gpio_num   = PWM_OUTPUT_IO,
        .speed_mode = PWM_MODE,
        .channel    = PWM_CHANNEL,
        .timer_sel  = PWM_TIMER,
        .duty       = 0,
        .hpoint     = 0
    };
    ledc_channel_config(&channel_conf);

    // --- Configuración de Interrupción por Temporizador (ESP Timer) ---
    const esp_timer_create_args_t timer_args = {
        .callback = &timer_callback,
        .name     = "sampling_timer"
    };

    esp_timer_handle_t timer_handle;
    esp_timer_create(&timer_args, &timer_handle);
    esp_timer_start_periodic(timer_handle, SAMPLE_PERIOD_US);

    // --- Bucle principal: Imprime el voltaje cada 200 ms ---
    while (1) {
        printf("ADC Raw: %4lu | Voltaje: %.2f V | Duty PWM: %lu\n", adc_val, voltage, pwm_duty);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}