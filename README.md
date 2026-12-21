# Banco de pruebas IoT para la detección temprana de clorofila y la prevención de la eutrofización con ESP32

**Sistemas Basados en Computador (SBC) · Grado en Ingeniería de Computadores**  
ETSI Sistemas Informáticos · Universidad Politécnica de Madrid

## 1. Grupo: Grupo SBCT07
**Espacio de trabajo:** [SharePoint del grupo](https://upm365.sharepoint.com/:f:/s/SBC26T07/IgBAdBJ5yBPKRKxoXX3uF3ADAXcSsdErNZUzHBQiQCJJGvU?e=bmdeiX)

| Miembro | Nombre y apellidos |
| --- | --- |
| 1 | Iván Capdevila Aguado |
| 2 | Daniel Carmona Ocaña |
| 3 | Brian Javier Martínez Celi |
| 4 | Eduardo Oliva Rodríguez |

## 2. Objetivo del proyecto

Construir un banco de pruebas de laboratorio que estime de forma continua la presencia de clorofila-a en muestras de agua, para detectar a tiempo una floración de algas y prevenir la eutrofización.

El equipo mide con un ESP32 tres magnitudes de la muestra: la luz roja y verde que la atraviesa (un LED RGB y una fotorresistencia enfrentados a ambos lados de un vaso), la turbidez (sensor SEN0189) y la temperatura (sonda DS18B20). Con ellas calcula un índice relativo de clorofila, lo muestra en una pantalla OLED y lo publica por MQTT en ThingsBoard, donde se definen las alarmas.

La calibración (cero con agua limpia y factor de turbidez con agua con sedimento) se hace desde una página web que sirve el propio ESP32, sin recompilar el firmware. Más detalle científico y de diseño en la [memoria del proyecto](docs/Memoria_Banco_Clorofila.pdf).

**Alcance:** es un banco de laboratorio con muestras preparadas, no una boya de campo. El índice es adimensional y relativo; no se convierte a µg/L de clorofila.

## 3. Prototipo final

| Electrónica y pantalla | Vaso dentro de la caja opaca |
| --- | --- |
| ![Electrónica y pantalla encendida](docs/img/prototipo.jpg) | ![Vaso con la muestra dentro de la caja](docs/img/prototipo-camara.jpg) |

## 4. Lista de componentes (Bill of Materials, BOM)

| Componente / modelo | Fabricante | Ref. fabricante | Cantidad | Función | Proveedor |
| --- | --- | --- | ---: | --- | --- |
| ESP32-WROOM-32 (placa de desarrollo de 38 pines) | AZ-Delivery | ND | 1 | Procesamiento y comunicaciones | Profesorado |
| Pmod OLED (SSD1306, 128 × 32) | Digilent | 410-222 | 1 | Pantalla de estado (SPI) | Profesorado |
| Sensor de turbidez Gravity SEN0189 | DFRobot | SEN0189 | 1 | Turbidez del agua (analógico, 5 V) | Profesorado |
| Sonda de temperatura sumergible DS18B20 | Analog Devices (Maxim) | DS18B20 | 1 | Temperatura del agua (1-Wire) | Profesorado |
| LED RGB de 5 mm, cátodo común | — | — | 1 | Emisor de luz roja y verde | Profesorado |
| Fotorresistencia (LDR, CdS) | — | — | 1 | Detector de la luz transmitida | Profesorado |
| Resistencia 470 Ω | — | — | 1 | Limitación de corriente del LED rojo | Profesorado |
| Resistencia 100 Ω | — | — | 1 | Limitación de corriente del LED verde | Profesorado |
| Resistencias 10 kΩ | — | — | 3 | Divisor de la LDR y divisor del sensor de turbidez (2) | Profesorado |
| Resistencia 4,7 kΩ | — | — | 1 | Pull-up del bus 1-Wire del DS18B20 | Profesorado |
| Protoboard | — | — | 2 | Montaje y conexiones | Profesorado |
| Cables Dupont macho-macho y macho-hembra | — | — | Varios | Interconexión | Profesorado |
| Vaso de vidrio y caja de cartón forrada de negro | — | — | 1 | Cámara óptica opaca | Material propio |

ND = no disponible.

## 5. Arquitectura del sistema

### 5.1. Diagrama de bloques

![Arquitectura del sistema](docs/img/arquitectura.png)

Los sensores van dentro de la cámara opaca. El ESP32 ejecuta cuatro tareas de FreeRTOS: la de muestreo envía cada medida por una cola a la de procesado, que calcula el índice y las alarmas; el resultado va a la pantalla y a ThingsBoard, y las alarmas se reenvían a Telegram desde ThingsBoard. Desde el navegador se fijan el cero y el factor de turbidez, que se guardan en la memoria no volátil (NVS).

### 5.2. Módulos del firmware

| Módulo | Responsabilidad |
| --- | --- |
| [main.c](main/main.c) | Arranque, colas, mutex y creación de las tareas |
| [calibracion.c](main/calibracion.c) | Parámetros de calibración en NVS, protegidos con un mutex |
| [sensores.c](main/sensores.c) | ADC, LED, DS18B20 por 1-Wire (implementado por software con CRC) e índice bruto |
| [pantalla.c](main/pantalla.c) | Pantalla SSD1306: Pmod OLED por SPI (por defecto) o módulo I²C, según `PANTALLA_I2C` |
| [red.c](main/red.c) | Wi-Fi en modo estación con punto de acceso de rescate y ahorro de energía |
| [servidor_web.c](main/servidor_web.c) | Página de estado, calibración y configuración |
| [telemetria.c](main/telemetria.c) | Cliente MQTT de ThingsBoard y atributos compartidos |

### 5.3. Tareas y comunicación entre tareas

| Tarea | Prioridad | Función | Comunicación |
| --- | ---: | --- | --- |
| `muestreo` | 5 | Ciclo de medida con periodo fijo (`vTaskDelayUntil`) | Envía cada muestra a una cola de 10 elementos |
| `procesado` | 4 | Aplica la calibración, calcula el índice y decide las alarmas | Cola de 1 elemento con sobrescritura hacia telemetría; copia protegida con mutex para la pantalla |
| `telemetria` | 3 | Publica el último resultado por MQTT | Lee la cola de resultados |
| `oled` | 2 | Refresca la pantalla cada 500 ms | Lee la copia protegida |

Ciclo de medida (unos 1,6 s): luz ambiente con el LED apagado, luz con el LED rojo, luz con el LED verde, turbidez y temperatura. Cada lectura de la LDR espera 200 ms a que se estabilice.

### 5.4. Índice de clorofila

Con `osc` (luz ambiente), `R` y `V` (luz con el LED rojo y verde), y `T` (turbidez):

```
R* = max(R − osc, 0)        V* = max(V − osc, 0)
b  = (V* − R*) / (V* + R*)                      índice bruto, entre −1 y 1
τ  = clamp((T_ref − T) / T_ref, 0, 1)           turbidez normalizada (el SEN0189 baja con la turbidez)
I  = b − b0 − k·τ                                índice final
```

El cero `b0` y la referencia `T_ref` se fijan con agua limpia; el factor `k` se calcula con agua con sedimento. La alarma salta si `I > umbral`; el riesgo de floración, si además la temperatura supera la temperatura de riesgo.

### 5.5. Parámetros técnicos del firmware

| Parámetro | Valor configurado | Referencia |
| --- | --- | --- |
| ESP-IDF | 5.3.1 | [sdkconfig](sdkconfig) |
| Versión del firmware | Identificador del commit de git | [CMakeLists.txt](CMakeLists.txt) |
| Nombre del proyecto | `banco_clorofila` | [CMakeLists.txt](CMakeLists.txt) |
| Periodo de muestreo | 5 s (mínimo 0,5 s; ajustable) | [calibracion.c](main/calibracion.c) |
| Umbral de alarma | 0,30 (ajustable, entre 0 y 1) | [calibracion.c](main/calibracion.c) |
| Temperatura de riesgo | 22 °C (ajustable) | [calibracion.c](main/calibracion.c) |
| ADC | ADC1, 12 bits, atenuación 12 dB, media de 64 lecturas | [sensores.c](main/sensores.c) |
| Wi-Fi | Estación con `WIFI_PS_MAX_MODEM` y `listen_interval` 3; punto de acceso de rescate | [red.c](main/red.c) |
| MQTT | `mqtt://eu.thingsboard.cloud`, QoS 1, usuario = token del dispositivo | [telemetria.c](main/telemetria.c), [Kconfig.projbuild](main/Kconfig.projbuild) |
| Particiones | Una aplicación (`factory`, 1 MB) | [sdkconfig](sdkconfig) |

## 6. Diseño electrónico y conexiones

### 6.1. Circuito esquemático

![Esquema de conexiones](docs/img/esquema.png)

El LDR forma un divisor con 10 kΩ a masa (más luz, más tensión). El SEN0189 se alimenta a 5 V y da hasta unos 4,5 V, por encima de los 3,3 V que admite el ESP32; por eso su salida pasa por un divisor de dos resistencias de 10 kΩ (como máximo 2,25 V en el pin). Las dos entradas analógicas están en el ADC1, porque el ADC2 no se puede usar con el Wi-Fi activo.

### 6.2. Pinout de conexiones

| Pin ESP32 | Componente | Pin periférico | Señal / función |
| --- | --- | --- | --- |
| GPIO36 (SP) | LDR + 10 kΩ a GND | Nodo del divisor | ADC1 canal 0: luz transmitida |
| GPIO39 (SN) | SEN0189 | Salida, tras el divisor 10 kΩ / 10 kΩ | ADC1 canal 3: turbidez |
| GPIO25 | LED RGB (rojo) | Ánodo del rojo, con 470 Ω | Emisor rojo |
| GPIO26 | LED RGB (verde) | Ánodo del verde, con 100 Ω | Emisor verde |
| GPIO4 | DS18B20 | Datos, con pull-up de 4,7 kΩ a 3,3 V | 1-Wire: temperatura |
| GPIO23 | Pmod OLED | SDIN (pin 2) | SPI: datos |
| GPIO18 | Pmod OLED | SCLK (pin 4) | SPI: reloj |
| GPIO5 | Pmod OLED | CS (pin 1) | SPI: selección |
| GPIO17 | Pmod OLED | D/C (pin 7) | Datos o comando |
| GPIO16 | Pmod OLED | RES (pin 8) | Reset |
| GPIO27 | Pmod OLED | VBATC (pin 9) | Alimentación del panel, activo a nivel bajo |
| GPIO14 | Pmod OLED | VDDC (pin 10) | Alimentación lógica, activo a nivel bajo |
| 3V3 | LDR, DS18B20, Pmod OLED (VCC, pin 6) | VCC | Alimentación 3,3 V |
| 5V (VIN) | SEN0189 | VCC | Alimentación 5 V |
| GND | Todos los componentes | GND | Masa común |

Los pines están definidos al principio de [sensores.c](main/sensores.c) y [pantalla.c](main/pantalla.c).

### 6.3. Cámara óptica

El LED RGB y la LDR se fijan a ambos lados de un vaso de vidrio, enfrentados y a la misma altura (unos 2 cm sobre el fondo). Las sondas de turbidez y de temperatura entran por arriba, fuera de la línea entre el LED y la LDR. Todo va dentro de una caja de cartón forrada de negro por dentro y con las rendijas tapadas, porque la luz ambiente es la mayor fuente de error.

## 7. Casos de uso y vídeos demostrativos

**Vídeo general del proyecto:** [ver en el SharePoint del grupo](https://upm365.sharepoint.com/:f:/s/SBC26T07/IgBAdBJ5yBPKRKxoXX3uF3ADAXcSsdErNZUzHBQiQCJJGvU?e=bmdeiX). La última columna indica el minuto de cada caso de uso.

| ID | Caso de uso | Acción del usuario o evento | Resultado esperado | Vídeo (MM:SS) |
| --- | --- | --- | --- | :---: |
| CU-01 | Configurar Wi-Fi y ThingsBoard | Conectarse a la red `BancoClorofila` y abrir `http://192.168.4.1` | Se guardan la red y el token en NVS y el equipo reinicia conectado | 00:48 (formulario) |
| CU-02 | Calibrar el cero | Con agua limpia en la caja, pulsar «Fijar cero» | El índice del agua limpia pasa a 0 | 01:00 |
| CU-03 | Calibrar el factor de turbidez | Con agua con sedimento, pulsar «Calibrar k» | El índice del agua con sedimento queda cerca de 0 | 02:24 |
| CU-04 | Medir una muestra | Introducir el vaso en la caja | Pantalla y monitor serie muestran índice, temperatura y turbidez | 03:18 |
| CU-05 | Publicar telemetría | El equipo mide cada 5 s | Las lecturas llegan a ThingsBoard | 03:54 (equipo conectado) |
| CU-06 | Detectar una floración | Medir la muestra con muchas algas | Alarma en la pantalla y en ThingsBoard | 04:27 |
| CU-07 | Cambiar parámetros en remoto | Modificar un atributo compartido en ThingsBoard | El equipo aplica y guarda el nuevo valor sin reiniciar | No grabado |

## 8. EVIDENCIAS sobre implementación de los retos de la asignatura

**Sí** indica que está implementado y comprobado; **Código** que está implementado en el firmware pero sin validar aún con el equipo real; **No** que no se ha implementado.

| Funcionalidad | ¿Implementado? | Descripción / evidencia |
| --- | :---: | --- |
| Sensores | Sí | LDR y SEN0189 por ADC, DS18B20 por 1-Wire; lecturas en el monitor serie (CU-04) |
| Actuadores | Sí | LED RGB conmutado por GPIO como emisor del sensor óptico |
| Plataforma IoT | Sí | Cliente MQTT de ThingsBoard con telemetría y atributos (CU-05) |
| ↳ Paneles de monitorización de datos | Parcial | Monitorización local en la pantalla OLED y en la web del ESP32; en ThingsBoard se reciben las lecturas, sin un panel propio documentado |
| ↳ Alarmas y reglas | Sí | El firmware calcula `alarma` y `riesgo`; ThingsBoard genera las alarmas WARNING y CRITICAL (CU-06) |
| Punto de acceso para configurar Wi-Fi y otros parámetros | Sí | Punto de acceso `BancoClorofila` y servidor web con calibración, Wi-Fi y ThingsBoard (CU-01 a CU-03) |
| Telegram unidireccional | Sí | Una regla de ThingsBoard reenvía cada alarma a Telegram (CU-06) |
| Telegram bidireccional | No | No implementado en este proyecto |
| Bluetooth | No | No se utiliza |
| Actualización remota de firmware (OTA) | No | No implementado en este proyecto |
| Estrategias de ahorro de consumo | Sí | Modem-sleep máximo del Wi-Fi y LED encendido solo 400 ms por ciclo |

### 8.0. Trazabilidad de los retos en el código fuente

| Funcionalidad | Implementación | Evidencia |
| --- | --- | --- |
| Sensores | [Medida](main/sensores.c), [índice](main/main.c), [1-Wire del DS18B20](main/sensores.c) | CU-04 |
| Actuadores | [LED RGB](main/sensores.c) | CU-04 |
| IoT | [Cliente MQTT y atributos](main/telemetria.c), [cola de resultados](main/main.c) | CU-05, CU-07 |
| Alarmas | [Cálculo de `alarma` y `riesgo`](main/main.c) | CU-06 |
| Punto de acceso | [Wi-Fi y AP de rescate](main/red.c), [servidor web](main/servidor_web.c), [persistencia](main/calibracion.c) | CU-01 a CU-03 |
| Bajo consumo | [Modem-sleep](main/red.c) | — |

### 8.1. Punto de acceso y configuración

Si no hay una red Wi-Fi guardada, o no se consigue conectar tras 8 intentos (20 s), el ESP32 crea la red `BancoClorofila` (WPA2, canal 1) con la dirección `192.168.4.1`. Una vez conectado a una red, si esta se cae, reintenta la conexión indefinidamente sin volver al punto de acceso.

El servidor web, disponible en el punto de acceso y en la red del laboratorio, ofrece estas rutas:

| Ruta | Método | Función |
| --- | --- | --- |
| `/` | GET | Estado de la red, lectura actual y formularios |
| `/cero` | POST | Fija el cero y la turbidez de referencia con la muestra actual |
| `/calibrark` | POST | Calcula el factor k con la muestra actual |
| `/wifi` | POST | Guarda la red Wi-Fi y reinicia |
| `/tb` | POST | Guarda el servidor y el token de ThingsBoard y reinicia |
| `/calib` | POST | Ajuste manual de todos los parámetros |

La página nunca devuelve la contraseña ni el token guardados: si el campo se deja vacío, se conserva el valor anterior.

![Página de configuración](docs/img/configuracion-ap.jpg)

### 8.2. Plataforma IoT: telemetría y atributos

En cada ciclo se publica en `v1/devices/me/telemetry`, con QoS 1, un JSON como este (la temperatura se omite si el DS18B20 no responde):

```json
{"indice":0.0123,"rojo":2190,"verde":1620,"turbidez":2485,"turbidez_norm":0.000,"temperatura":16.2,"alarma":false,"riesgo":false}
```

Al conectar, el dispositivo pide los atributos compartidos `umbral`, `k`, `periodo`, `cero` y `temp_riesgo` y se suscribe a sus cambios; cada cambio se aplica y se guarda en NVS sin reiniciar. El servidor y el token se pueden fijar en `menuconfig` (apartado «Banco de clorofila») o desde la web.

En ThingsBoard hay dos alarmas: «Clorofila alta» (WARNING), sobre `indice`, y «Riesgo de floración» (CRITICAL), sobre `indice` y `temperatura`.

### 8.3. Telegram

Una regla de ThingsBoard reenvía cada alarma creada a un bot de Telegram. En las pruebas del 17/12/2026 llegaron los avisos WARNING y CRITICAL con el índice medido.

### 8.4. Actualización remota del firmware (OTA)

No implementada en este proyecto. El proyecto usa una tabla de particiones de una sola aplicación; para añadir OTA habría que pasar a dos particiones, como en el hito 6 de la asignatura.

### 8.5. Política de ahorro energético

El Wi-Fi trabaja en modo Modem-sleep máximo (`WIFI_PS_MAX_MODEM`) con un intervalo de escucha de 3 balizas: la radio se despierta cada unos 300 ms en lugar de en cada baliza, y la conexión MQTT se mantiene. No se usan Light-sleep ni Deep-sleep porque el muestreo es continuo y cada despertar obligaría a reconectar el Wi-Fi y el broker. El LED solo se enciende 400 ms por ciclo de 5 s.

No se ha medido el consumo real del equipo.

## 9. Calibración y procedimiento de pruebas

El procedimiento completo está en la [memoria](docs/Memoria_Banco_Clorofila.pdf) (apartado 8). En resumen, con el vaso siempre en la misma posición y a la misma altura de llenado:

1. **Cero:** con agua limpia (muestra A), esperar 15 s y pulsar «Fijar cero» en la web.
2. **Factor k:** con agua con una cucharada de tierra removida (muestra B), esperar unos 10 s y pulsar «Calibrar k».
3. **Algas:** medir 5 lecturas de la muestra con pocas algas (C) y de la muestra con muchas (D), y fijar el umbral en la media de sus índices.
4. **Respuesta gradual:** medir diluciones de D al 100 %, 50 %, 25 % y 12,5 %.
5. **Riesgo de floración:** repetir D con agua templada, por encima de 22 °C.

### 9.1. Resultados preliminares

Medidas hechas todavía **sin caja opaca**, con la luz del aula encendida, y sin calibrar (cuentas del ADC):

| Condición | `osc` | `R − osc` | `V − osc` | Índice bruto `b` |
| --- | --- | --- | --- | --- |
| LED y LDR alineados a través del agua | 1441–1509 | 2060–2310 | 1570–1670 | −0,10 a −0,18 |
| Alineación parcial | 1842–1879 | 340–555 | 195–310 | −0,14 a −0,39 |
| Haz tapado | 1470–1970 | ≈ 0 | ≈ 0 | Indeterminado (salta a ±1) |

Con el haz alineado, el LED aporta más de 1500 cuentas por color, suficiente para medir. La luz ambiente es la mayor fuente de error: el fondo varía entre 1450 y 3780 cuentas según la iluminación y las sombras, por lo que las medidas definitivas se hicieron dentro de la caja opaca.

### 9.2. Resultados de las muestras

Medidas del 17/12/2026 en la caja opaca. Media y desviación típica de cinco lecturas por muestra.

| Muestra | Índice medio | Desviación | Turbidez normalizada | Temperatura (°C) | Alarma |
| --- | --- | --- | --- | --- | --- |
| A (agua limpia) | 0,012 | 0,006 | 0,000 | 15,0 | No |
| B (agua con sedimento) | 0,000 | 0,010 | 0,069 | 15,9 | No |
| C (pocas algas) | 0,203 | 0,005 | 0,027 | 18,0 | No |
| D (muchas algas) | 0,803 | 0,020 | 0,038 | 18,3 | Sí |

Valores calibrados: `b0` = 0,1505 · `T_ref` = 2416 · `k` = 0,0457 · umbral = 0,30.

## 10. Limitaciones y aspectos de mejora

| Limitación / mejora | Impacto | Mejora propuesta |
| --- | --- | --- |
| Sin señal del LED, el índice salta a ±1 | Falsas alarmas si el haz se tapa | Descartar las lecturas con menos de unas 100 cuentas de señal sobre la luz ambiente |
| La luz ambiente domina la lectura | Medidas poco repetibles fuera de la caja | Cámara opaca estable y fija |
| LDR lenta y no lineal | Limita la velocidad y la exactitud | Fotodiodo o sensor de color digital |
| Solo dos colores (rojo y verde) | El índice mezcla la clorofila con otros pigmentos | Añadir un canal azul (unos 430 nm) |
| Índice relativo, sin unidades | No se puede comparar con la clasificación trófica en µg/L | Calibrar frente a un espectrofotómetro |
| Montaje sobre protoboard y caja de cartón | No apto para exteriores | Envolvente estanca |
| Sin actualización remota | El firmware se cambia por cable | OTA con dos particiones de aplicación |
| Consumo y autonomía no medidos | No se puede dimensionar una alimentación autónoma | Medir la corriente del equipo completo |

## 11. Coste y dedicación reales

### 11.1. Coste en materiales

El material lo ha facilitado el profesorado, así que el grupo no ha pagado nada. Reposición estimada: precios de tienda con IVA consultados el 21/12/2026. ND = no disponible.

| Componente | Cantidad | Origen | Coste unitario real (€) | Importe pagado (€) | Reposición estimada (€) |
| --- | ---: | --- | ---: | ---: | ---: |
| ESP32-WROOM-32 | 1 | Profesorado | 0 | 0 | 10,99 |
| Pmod OLED | 1 | Profesorado | 0 | 0 | 17,56 |
| Sensor de turbidez SEN0189 | 1 | Profesorado | 0 | 0 | 10,81 |
| Sonda DS18B20 | 1 | Profesorado | 0 | 0 | 7,59 |
| LED RGB, LDR y resistencias | Varios | Profesorado | 0 | 0 | ND |
| Protoboards y cables | Varios | Profesorado | 0 | 0 | ND |
| **Total** | | | | **0** | **46,95** (solo componentes con precio) |

### 11.2. Horas de trabajo reales (horas-persona)

Estimación: unos dos meses a unas 6 horas semanales por persona. El reparto por actividad es aproximado.

| Actividad | Iván | Daniel | Brian | Eduardo | Total (h) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Diseño y selección de hardware | 6 | 6 | 6 | 6 | 24 |
| Código de sensores y pantalla | 10 | 10 | 10 | 10 | 40 |
| Red, servidor web y MQTT | 8 | 8 | 8 | 8 | 32 |
| ThingsBoard y alarmas | 6 | 6 | 6 | 6 | 24 |
| Montaje, calibración y pruebas | 12 | 12 | 12 | 12 | 48 |
| Documentación | 6 | 6 | 6 | 6 | 24 |
| **Total** | **48** | **48** | **48** | **48** | **192** |

## 12. Versiones de software y librerías utilizadas

| Elemento | Versión |
| --- | --- |
| IDE | Espressif-IDE 3.1.0 |
| Framework | ESP-IDF 5.3.1 |
| Compilador | xtensa-esp-elf esp-13.2.0 (20240530) |
| CMake | 3.24.0 |
| Python de ESP-IDF | 3.11.2 |
| esptool | 4.8.1 |
| Plataforma IoT | ThingsBoard Cloud (`eu.thingsboard.cloud`) |
| Componentes de ESP-IDF | FreeRTOS, `esp_adc`, `driver` (GPIO y SPI), `nvs_flash`, `esp_wifi`, `esp_netif`, `esp_event`, `esp_http_server`, `mqtt`, `json` (cJSON) |

El proyecto no usa componentes externos: el protocolo 1-Wire del DS18B20 y el controlador de la pantalla SSD1306 están implementados en el propio código.

## 13. Compilación y grabación

Con el entorno de ESP-IDF 5.3.1 cargado:

```bash
idf.py build
```

Opcionalmente, antes de compilar se pueden fijar el servidor y el token de ThingsBoard con `idf.py menuconfig`, en «Banco de clorofila»; también se pueden cambiar después desde la web del equipo.

Con la placa de este proyecto, el grabador automático de Espressif-IDE no consigue ponerla en modo de descarga. Se graba a mano: mantener pulsado **BOOT**, pulsar y soltar **EN** y soltar **BOOT**; después, desde la carpeta `build`:

```bash
python -m esptool --chip esp32 -p COM3 -b 115200 --before no_reset --after hard_reset write_flash "@flash_args"
idf.py -p COM3 monitor --no-reset
```

Sustituir `COM3` por el puerto de la placa. Para usar el módulo OLED I²C de 4 pines (SDA = GPIO21, SCL = GPIO22, dirección 0x3C) en lugar de la Pmod OLED, poner `PANTALLA_I2C` a `1` en [pantalla.c](main/pantalla.c).

## 14. Estructura del repositorio

```
.
├── CMakeLists.txt        proyecto banco_clorofila
├── sdkconfig             configuración de ESP-IDF
├── main/                 código del firmware (ver apartado 5.2)
│   ├── main.c  calibracion.c  sensores.c  pantalla.c
│   └── red.c  servidor_web.c  telemetria.c  Kconfig.projbuild
└── docs/
    ├── Memoria_Banco_Clorofila.pdf
    └── img/              capturas y diagramas
```

## 15. Licencia

Código basado en la plantilla de aplicación de ESP-IDF, de dominio público (CC0). Ver [LICENSE](LICENSE).
