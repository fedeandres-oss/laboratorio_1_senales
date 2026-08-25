#include <stdio.h>
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_vfs_dev.h"
#include "esp_timer.h"

#include "esp_adc/adc_oneshot.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_task_wdt.h"


// =============================================================================
// CONFIGURACIÓN
// =============================================================================

#define TOGGLE_PIN          GPIO_NUM_2

#define ADC_CHANNEL         ADC_CHANNEL_6
#define ADC_UNIT            ADC_UNIT_1


// =============================================================================
// FRECUENCIA DE MUESTREO
// =============================================================================

// 500 Hz
// T = 1 / 500 = 0.002 s = 2 ms

#define SAMPLE_PERIOD_US    2000


// =============================================================================
// CONVERSIÓN ADC
// =============================================================================

#define ADC_MAX_RAW         4095.0f
#define V_REF               3.3f


// =============================================================================
// UART
// =============================================================================

#define CONSOLE_UART_NUM     UART_NUM_0

#define CONSOLE_RX_BUF_SIZE  256
// 1. Cambia el Baud Rate a 921600
#define CONSOLE_BAUD_RATE    921600

// 2. Aumenta el buffer TX de la UART para absorber picos
#define CONSOLE_TX_BUF_SIZE  4096


// =============================================================================
// COLA DE MUESTRAS
// =============================================================================

// Puede almacenar hasta 500 muestras pendientes.
// A 500 Hz equivale a aproximadamente 1 segundo de margen.

#define ADC_QUEUE_SIZE       500


// =============================================================================
// VARIABLES GLOBALES
// =============================================================================

static const char *TAG = "ADC_SAMPLING";

static adc_oneshot_unit_handle_t adc_handle;

static esp_timer_handle_t timer_handle;

static QueueHandle_t adc_queue;


// Contador de muestras que no pudieron entrar en la cola
static volatile uint32_t lost_samples = 0;


// Contador total de muestras tomadas
static volatile uint32_t total_samples = 0;


// Estado del pin de prueba
static volatile bool toggle_state = false;


// =============================================================================
// CALLBACK DEL TIMER
// =============================================================================
//
// Este callback se ejecuta cada 2 ms.
//
// IMPORTANTE:
// esp_timer utiliza por defecto un callback ejecutado desde la tarea
// de esp_timer, por lo que podemos utilizar xQueueSend() normalmente.
//
// =============================================================================

static void timer_callback(void *arg)
{
    int adc_value = 0;

    // -------------------------------------------------------------
    // 1. Cambiar estado del GPIO de prueba
    // -------------------------------------------------------------

    toggle_state = !toggle_state;

    gpio_set_level(
        TOGGLE_PIN,
        toggle_state
    );


    // -------------------------------------------------------------
    // 2. Leer ADC
    // -------------------------------------------------------------

    esp_err_t ret = adc_oneshot_read(
        adc_handle,
        ADC_CHANNEL,
        &adc_value
    );

    if (ret != ESP_OK)
    {
        return;
    }


    // -------------------------------------------------------------
    // 3. Guardar la muestra en la cola
    // -------------------------------------------------------------

    uint16_t raw_value = (uint16_t)adc_value;

    BaseType_t result = xQueueSend(
        adc_queue,
        &raw_value,
        0
    );


    // -------------------------------------------------------------
    // 4. Comprobar si la cola estaba llena
    // -------------------------------------------------------------

    if (result != pdTRUE)
    {
        lost_samples++;
    }
    else
    {
        total_samples++;
    }
}


// =============================================================================
// INICIALIZACIÓN GPIO
// =============================================================================

static void init_gpio(void)
{
    gpio_config_t io_conf = {

        .pin_bit_mask = (1ULL << TOGGLE_PIN),

        .mode = GPIO_MODE_OUTPUT,

        .pull_up_en = GPIO_PULLUP_DISABLE,

        .pull_down_en = GPIO_PULLDOWN_DISABLE,

        .intr_type = GPIO_INTR_DISABLE,
    };

    ESP_ERROR_CHECK(
        gpio_config(&io_conf)
    );


    gpio_set_level(
        TOGGLE_PIN,
        0
    );
}


// =============================================================================
// INICIALIZACIÓN ADC
// =============================================================================

static void init_adc(void)
{
    // -------------------------------------------------------------
    // Inicializar unidad ADC
    // -------------------------------------------------------------

    adc_oneshot_unit_init_cfg_t init_config = {

        .unit_id = ADC_UNIT,
    };


    ESP_ERROR_CHECK(
        adc_oneshot_new_unit(
            &init_config,
            &adc_handle
        )
    );


    // -------------------------------------------------------------
    // Configuración del canal
    // -------------------------------------------------------------

    adc_oneshot_chan_cfg_t config = {

        .bitwidth = ADC_BITWIDTH_12,

        .atten = ADC_ATTEN_DB_11,
    };


    ESP_ERROR_CHECK(
        adc_oneshot_config_channel(
            adc_handle,
            ADC_CHANNEL,
            &config
        )
    );
}


// =============================================================================
// INICIALIZACIÓN TIMER
// =============================================================================

static void init_hardware_timer(void)
{
    const esp_timer_create_args_t timer_args = {

        .callback = &timer_callback,

        .name = "adc_sampler_timer",
    };


    ESP_ERROR_CHECK(
        esp_timer_create(
            &timer_args,
            &timer_handle
        )
    );


    // -------------------------------------------------------------
    // Timer periódico de 2 ms
    // -------------------------------------------------------------

    ESP_ERROR_CHECK(
        esp_timer_start_periodic(
            timer_handle,
            SAMPLE_PERIOD_US
        )
    );
}


// =============================================================================
// INICIALIZACIÓN UART
// =============================================================================

static void init_console_uart_driver(void)
{
    // -------------------------------------------------------------
    // Instalar driver UART
    // -------------------------------------------------------------

    ESP_ERROR_CHECK(
        uart_driver_install(
            CONSOLE_UART_NUM,

            CONSOLE_RX_BUF_SIZE,

            CONSOLE_TX_BUF_SIZE,

            0,

            NULL,

            0
        )
    );


    // -------------------------------------------------------------
    // Configuración UART
    // -------------------------------------------------------------

    uart_config_t uart_config = {

        .baud_rate = CONSOLE_BAUD_RATE,

        .data_bits = UART_DATA_8_BITS,

        .parity = UART_PARITY_DISABLE,

        .stop_bits = UART_STOP_BITS_1,

        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,

        .source_clk = UART_SCLK_DEFAULT,
    };


    ESP_ERROR_CHECK(
        uart_param_config(
            CONSOLE_UART_NUM,
            &uart_config
        )
    );


    // -------------------------------------------------------------
    // Hacer que stdout utilice el driver UART
    // -------------------------------------------------------------

    esp_vfs_dev_uart_use_driver(
        CONSOLE_UART_NUM
    );
}


// =============================================================================
// FUNCIÓN PRINCIPAL
// =============================================================================
void app_main(void)
{
    // 1. Mensaje directo al entrar
    printf("\n=== ENTRANDO A APP_MAIN ===\n");

    // 2. Probar GPIO
    printf("[1/4] Inicializando GPIO...\n");
    init_gpio();
    printf("[1/4] GPIO OK.\n");

    // 3. Probar ADC
    printf("[2/4] Inicializando ADC...\n");
    init_adc();
    printf("[2/4] ADC OK.\n");

    // 4. Crear Cola
    printf("[3/4] Creando cola...\n");
    adc_queue = xQueueCreate(ADC_QUEUE_SIZE, sizeof(uint16_t));
    if (adc_queue == NULL)
    {
        printf("ERROR: No se pudo crear la cola.\n");
        return;
    }
    printf("[3/4] Cola OK.\n");

    // 5. Probar Timer
    printf("[4/4] Iniciando Timer...\n");
    init_hardware_timer();
    printf("[4/4] Timer OK.\n");

    printf("=== SISTEMA INICIALIZADO CORRECTAMENTE ===\n");

    // Variables para el bucle
    uint16_t raw = 0;
    uint32_t sample_counter = 0;
    int64_t last_time = esp_timer_get_time();

    while (1)
    {
        if (xQueueReceive(adc_queue, &raw, portMAX_DELAY) == pdTRUE)
        {
            float voltage = ((float)raw / ADC_MAX_RAW) * V_REF;
            
            // Enviar datos
            printf("%u,%.4f\n", raw, voltage);

            // Verificación de frecuencia por segundo
            sample_counter++;
            int64_t current_time = esp_timer_get_time();

        }
    }
}