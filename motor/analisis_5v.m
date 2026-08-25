%% ============================================================
%  ANALISIS DE VELOCIDAD ANGULAR DEL MOTOR
%  Importa datos del encoder, calcula estadisticas y FFT
%  (ancho de banda) sobre el tramo de regimen permanente.
%  ============================================================
clear; clc; close all;

%% 1. Leer archivo de datos
filename = '5v.txt';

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
t_inicio_ss = 2.69;   % <-- AJUSTAR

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

%% 5. FFT y ancho de banda (sobre el tramo estable, sin componente DC)
Ts = mean(diff(t_ss));   % periodo de muestreo real (s)
Fs = 1/Ts;                % frecuencia de muestreo (Hz)

omega_detrend = omega_ss - mean(omega_ss);  % quitar el promedio (DC)

N  = length(omega_detrend);
Y  = fft(omega_detrend);

P2 = abs(Y/N);
P1 = P2(1:floor(N/2)+1);

P1(2:end-1) = 2*P1(2:end-1);

f = Fs*(0:floor(N/2))/N;

% Forzar ambos como vectores fila: si quedan con orientaciones distintas
% (uno columna, otro fila), las comparaciones elemento a elemento de
% mas abajo se expanden a una matriz NxN en vez de comparar 1 a 1,
% y eso rompe los indices al usarlos sobre f.
P1 = P1(:)';
f  = f(:)';

figure;
plot(f, P1);
xlabel('Frecuencia (Hz)');
ylabel('|Amplitud|');
title('Espectro de frecuencia de la velocidad angular (FFT)');
grid on;
% Ancho de banda: primera frecuencia (despues del pico) donde la
% magnitud cae por debajo de -3dB (0.707) del valor maximo del espectro
[P1_max, idx_max] = max(P1);

umbral = P1_max / sqrt(2);

idx_bw = find(P1 < umbral & f > f(idx_max), 1, 'first');

if isempty(idx_bw)
    ancho_de_banda = f(end);
else
    ancho_de_banda = f(idx_bw);
end

fprintf('Ancho de banda (-3dB): %.4f Hz\n', ancho_de_banda);

%% 6. Resumen para llenar la tabla
fprintf('\n=== Fila para tu tabla ===\n');
fprintf('Voltaje aplicado:     %.2f V\n', voltaje_aplicado);
fprintf('Velocidad promedio:   %.4f rad/s\n', velocidad_promedio);
fprintf('Desviacion estandar:  %.4f rad/s\n', desviacion_estandar);
fprintf('Ancho de banda:       %.4f Hz\n', ancho_de_banda);