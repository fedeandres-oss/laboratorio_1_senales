import serial
import collections
import numpy as np
import matplotlib.pyplot as plt
import matplotlib.animation as animation
 
# ==============================================================================
# CONFIGURACIÓN DEL EXPERIMENTO
# ==============================================================================
PORT = 'COM3'
BAUD_RATE = 115200
FS = 500.0            # Frecuencia de muestreo del ESP32 (Hz)
TS_MS = (1.0 / FS) * 1000 # Período de muestreo = 2.0 ms

FREQ_SENAL = 75.0    # Frecuencia del generador

# *** CAMBIO CLAVE: FIJAR TIEMPO A 18 ms ***
MAX_TIME_MS = 18.0
DISPLAY_SAMPLES = int(round(MAX_TIME_MS / TS_MS)) # 18 ms / 2 ms = 9 muestras

# Parámetros de buffer
SAMPLES_PER_CYCLE = int(round(FS / FREQ_SENAL))
TOTAL_BUFFER_SIZE = max(DISPLAY_SAMPLES * 3, SAMPLES_PER_CYCLE * 3)

# Vector de tiempo fijo hasta 18 ms
time_vector_ms = np.arange(DISPLAY_SAMPLES) * TS_MS

# Buffer circular de datos
data_buffer = collections.deque([0.0] * TOTAL_BUFFER_SIZE, maxlen=TOTAL_BUFFER_SIZE)

try:
    ser = serial.Serial(PORT, BAUD_RATE, timeout=0.1)
    ser.reset_input_buffer()
    print(f"Conectado a {PORT}. Procesando f = {FREQ_SENAL} Hz...")
except Exception as e:
    print(f"Error al abrir puerto serial: {e}")
    exit()

# ==============================================================================
# CÁLCULOS TEÓRICOS
# ==============================================================================
fn_calc = FREQ_SENAL / FS                          # Frecuencia normalizada
period_theoretical_ms = (1.0 / FREQ_SENAL) * 1000 # Período en ms

# ==============================================================================
# CONFIGURACIÓN DE LA GRÁFICA Y PANEL DE RESULTADOS
# ==============================================================================
fig = plt.figure(figsize=(12, 5))
gs = fig.add_gridspec(1, 2, width_ratios=[2.5, 1])

# Subplot 1: Gráfica de la señal
ax_plot = fig.add_subplot(gs[0])
line, = ax_plot.plot(time_vector_ms, [0.0] * DISPLAY_SAMPLES, color='#1f77b4', lw=2, marker='o', ms=4)

ax_plot.set_ylim(-0.1, 3.4)

# *** FIJAR EL LÍMITE DEL EJE X A 18 ms ***
ax_plot.set_xlim(0, MAX_TIME_MS)

ax_plot.set_title(f"Señal ADC ESP32 - (f = {FREQ_SENAL} Hz | Fs = {FS} Hz)")
ax_plot.set_xlabel("Tiempo (ms)")
ax_plot.set_ylabel("Voltaje (V)")
ax_plot.grid(True, alpha=0.4)
ax_plot.axvline(x=period_theoretical_ms, color='r', linestyle='--', alpha=0.7, label=f'Fin Período ({period_theoretical_ms:.1f} ms)')
ax_plot.legend(loc="upper right")

# Subplot 2: Panel de texto con los cálculos
ax_info = fig.add_subplot(gs[1])
ax_info.axis('off')

rect = plt.Rectangle((0.05, 0.05), 0.9, 0.9, fill=False, edgecolor='#1f77b4', lw=2, transform=ax_info.transAxes)
ax_info.add_patch(rect)

info_text = ax_info.text(0.1, 0.5, "", transform=ax_info.transAxes, fontsize=11, verticalalignment='center', fontfamily='monospace')

# ==============================================================================
# FUNCIÓN DE ACTUALIZACIÓN
# ==============================================================================
def update(frame):
    while ser.in_waiting:
        try:
            val_str = ser.readline().decode('utf-8', errors='ignore').strip()
            if not val_str or val_str.startswith('#'):
                continue

            parts = val_str.split(',')
            if len(parts) == 2:
                volt = float(parts[1])
                data_buffer.append(volt)
        except (ValueError, IndexError):
            pass
        except Exception as e:
            print(f"Error leyendo trama: {e}")
            pass

    raw_array = np.array(data_buffer)

    # Nivel medio para trigger por software
    v_min, v_max = np.min(raw_array), np.max(raw_array)
    offset_medio = (v_min + v_max) / 2.0

    # Detección de cruces por cero ascendentes
    crossings = np.where((raw_array[:-1] < offset_medio) & (raw_array[1:] >= offset_medio))[0]

    N_obs = DISPLAY_SAMPLES
    segment = raw_array[-DISPLAY_SAMPLES:]

    # Alineación por trigger
    for idx_start in crossings:
        if idx_start + DISPLAY_SAMPLES <= len(raw_array):
            segment = raw_array[idx_start : idx_start + DISPLAY_SAMPLES]
            
            if len(crossings) >= 2:
                N_obs = crossings[1] - crossings[0]
            break

    # Cálculo de métricas
    fn_obs = 1.0 / N_obs if N_obs > 0 else 0.0
    diff_fn = abs(fn_calc - fn_obs)

    # Actualizar trazado
    line.set_ydata(segment)

    # Actualizar panel de texto
    info_str = (
        "===== RESULTADOS =====\n\n"
        f"F_analógica  : {FREQ_SENAL:.1f} Hz\n"
        f"F_muestreo   : {FS:.1f} Hz\n\n"
        f"Muestras/Ciclo(N): {N_obs}\n\n"
        f"Fn Calculada : {fn_calc:.4f}\n"
        f" (f / Fs)\n\n"
        f"Fn Observada : {fn_obs:.4f}\n"
        f" (1 / N)\n\n"
        f"Diferencia   : {diff_fn:.4f}\n"
        "======================"
    )
    info_text.set_text(info_str)

    return line, info_text

# ==============================================================================
# EJECUCIÓN DE LA ANIMACIÓN
# ==============================================================================
ani = animation.FuncAnimation(
    fig, 
    update, 
    interval=30, 
    blit=True, 
    cache_frame_data=False
)

plt.tight_layout()
plt.show()

ser.close()
print("Puerto serial cerrado.")