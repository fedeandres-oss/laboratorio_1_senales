%% ============================================================
%  ANALISIS DE VELOCIDAD ANGULAR DEL MOTOR
%  Importa datos del encoder, calcula estadisticas y FFT
%  (ancho de banda) sobre el tramo de regimen permanente.
%  ============================================================
clear; clc; close all;

%% 1. Leer archivo de datos
filename = '6V.txt';

if ~isfile(filename)
    error(['No se encontro el archivo "%s" en la carpeta actual de MATLAB.\n' ...
           'Carpeta actual: %s\n' ...
           'Solucion: copia "datos_motor.txt" a esa carpeta, o cambia ' ...
           '"filename" arriba por la ruta completa del archivo ' ...
           '(ej. ''C:\\Users\\tuUsuario\\Downloads\\datos_motor.txt'').'], ...
           filename, pwd);
end

fid = fopen(filename, 'r');
if fid == -1
    error('No se pudo abrir "%s" aunque el archivo existe. Revisa permisos.', filename);
end

voltaje_linea = fgetl(fid);                  % 1ra linea = voltaje aplicado (V)
fgetl(fid);                                   % 2da linea en blanco
fclose(fid);

% Extrae el primer numero de la linea (soporta "5", "5V", "5 V", "5,0V", etc.)
token = regexp(voltaje_linea, '[-+]?\d+([.,]\d+)?', 'match', 'once');
token = strrep(token, ',', '.');
voltaje_aplicado = str2double(token);

if isnan(voltaje_aplicado)
    warning(['No se pudo leer el voltaje de la primera linea del archivo ' ...
             '("%s"). Ajustalo manualmente abajo si es necesario.'], voltaje_linea);
    % voltaje_aplicado = 5;   % <-- descomenta y ajusta si prefieres ponerlo a mano
end

% Datos numericos a partir de la linea 3 (Tiempo_ms,Pulsos,X_m,Omega_rad_s)
data = readmatrix(filename, 'NumHeaderLines', 2);

% Elimina filas incompletas/corruptas (por ejemplo si el archivo termina
% con una linea en blanco o un espacio extra, readmatrix agrega una fila
% de NaN al final; si se cuela en el analisis, daña la FFT completa).
filas_antes = size(data,1);
data = data(~any(isnan(data), 2), :);
filas_eliminadas = filas_antes - size(data,1);
if filas_eliminadas > 0
    fprintf('Se eliminaron %d fila(s) con datos invalidos (NaN) del archivo.\n', filas_eliminadas);
end

tiempo_ms   = data(:,1);
pulsos      = data(:,2);
x_m         = data(:,3);
omega_rad_s = data(:,4);

tiempo_s = tiempo_ms / 1000;

fprintf('Voltaje aplicado: %.2f V\n', voltaje_aplicado);

%% 2. Graficar velocidad angular completa para ubicar el tramo estable
figure;
plot(tiempo_s, omega_rad_s, 'b');
xlabel('Tiempo (s)');
ylabel('Velocidad angular \omega (rad/s)');
title('Velocidad angular del motor - identifique el tramo estable');
grid on;

%% 3. Definir el tramo de regimen permanente (steady-state)
% >>> CAMBIA este valor viendo la grafica: el segundo donde el motor
%     deja de acelerar y la señal empieza a oscilar alrededor de un
%     valor constante.
t_inicio_ss = ;   % <-- AJUSTAR

idx_ss = tiempo_s >= t_inicio_ss;
t_ss     = tiempo_s(idx_ss);
omega_ss = omega_rad_s(idx_ss);

if isempty(t_ss)
    error(['El tramo estable quedo vacio: t_inicio_ss = %.2f s es mayor ' ...
           'que la duracion total de los datos de este archivo (%.2f s).\n' ...
           'Mira la grafica que se acaba de abrir y baja el valor de ' ...
           't_inicio_ss (arriba en el script) a un tiempo dentro de ese rango.'], ...
           t_inicio_ss, max(tiempo_s));
end

% Verificacion visual del tramo elegido
hold on;
plot(t_ss, omega_ss, 'r', 'LineWidth', 1.5);
legend('Señal completa', 'Tramo estable seleccionado', 'Location', 'best');

%% 4. Parametros estadisticos (solo regimen permanente)
velocidad_promedio  = mean(omega_ss);
desviacion_estandar = std(omega_ss);

fprintf('\n--- Estadisticas en regimen permanente ---\n');
fprintf('Velocidad promedio:  %.4f rad/s\n', velocidad_promedio);
fprintf('Desviacion estandar: %.8f rad/s\n', desviacion_estandar);

%% 5. FFT y ancho de banda

Ts = mean(diff(t_ss));
Fs = 1/Ts;

fprintf('\n--- Parametros de muestreo ---\n');
fprintf('Periodo de muestreo: %.6f s\n', Ts);
fprintf('Frecuencia de muestreo: %.4f Hz\n', Fs);

% Quitar componente DC
omega_detrend = omega_ss - mean(omega_ss);

N = length(omega_detrend);

% FFT
Y = fft(omega_detrend);

% Espectro de dos lados
P2 = abs(Y/N);

% Espectro de un solo lado
P1 = P2(1:floor(N/2)+1);

if length(P1) > 2
    P1(2:end-1) = 2*P1(2:end-1);
end

f = Fs*(0:floor(N/2))/N;

% Asegurar vectores fila
P1 = P1(:)';
f = f(:)';

%% Graficar FFT

figure;
plot(f, P1, 'LineWidth', 1.5);
grid on;

xlabel('Frecuencia (Hz)');
ylabel('Amplitud');
title('Espectro de frecuencia de la velocidad angular');

xlim([0 Fs/2]);

%% Buscar frecuencia dominante

[P1_max, idx_max] = max(P1);

f_pico = f(idx_max);

fprintf('\n--- FFT ---\n');
fprintf('Amplitud maxima: %.6f\n', P1_max);
fprintf('Frecuencia dominante: %.4f Hz\n', f_pico);

%% Calculo de ancho de banda -3 dB

umbral = P1_max/sqrt(2);

% Buscar puntos posteriores al pico
idx_busqueda = find(f > f_pico);

idx_bw = [];

for k = idx_busqueda

    if P1(k) <= umbral

        idx_bw = k;
        break;

    end

end

if isempty(idx_bw)

    ancho_de_banda = NaN;

    fprintf('No se encontro una frecuencia de corte -3 dB.\n');

else

    ancho_de_banda = f(idx_bw);

    fprintf('Ancho de banda (-3dB): %.4f Hz\n', ...
        ancho_de_banda);

end

%% Mostrar umbral de -3 dB

hold on;

yline(umbral, '--');

xline(f_pico, '--');

if ~isempty(idx_bw)

    xline(ancho_de_banda, '--');

end

legend('FFT', '-3 dB', ...
       'Frecuencia dominante', ...
       'Frecuencia de corte', ...
       'Location','best');