# Banco de Pruebas de clorofila y Eutrofizacion con ESP32

Este proyecto está desarrollado por  @brianjavierbm-debug, @ivancapdea, @eduOliva989, @DanielCarmonaOc
# 🌊 Banco de Pruebas IoT: Detección Temprana de Clorofila y Prevención de Eutrofización

## 📝 Descripción del Proyecto
Este proyecto consiste en el desarrollo de un banco de pruebas de laboratorio y estación de análisis de muestras de agua basado en el microcontrolador ESP32. Su objetivo principal es la monitorización continua e *in situ* de los niveles de clorofila-a en masas de agua dulce (ríos, embalses, estanques y lagos) para predecir y prevenir procesos de eutrofización y anoxia.

Para superar las incertidumbres asociadas a la dispersión de luz por sedimentos y aislar el entorno de medida, la estructura del proyecto consiste en un banco de ensayos con cubeta de medición opaca controlada. 

## 🔬 Fundamentos Científicos y Corrección Óptica
La clorofila-a presenta un pico característico de reflectancia y absorción óptica en el espectro del Infrarrojo Cercano (NIR, ~660 nm - 850 nm). Sin embargo, los sedimentos y partículas de tierra en suspensión (turbidez) generan una dispersión óptica en esa misma banda que puede producir falsos positivos.

Para resolver esta limitación, el firmware del ESP32 implementa una fórmula de corrección diferencial en tiempo real:

> **Índice Clorofila Corregido = Lectura NIR - (k * Lectura Turbidez)**

Donde *k* es un factor de ponderación calibrado que resta la opacidad provocada por sedimentos inorgánicos, aislando la respuesta espectral exclusiva de la biomasa vegetal.

Además, el sistema monitoriza la temperatura, ya que la tasa de duplicación algal se acelera notablemente a partir de los 20-22°C. El sensor sumergible permite predecir el riesgo inminente de floración algal.

## ⚙️ Características Técnicas y Firmware
El firmware se desarrolla sobre el entorno **ESP-IDF** utilizando el sistema operativo en tiempo real **FreeRTOS**.

### Sensores Integrados
El sistema integra una combinación de tres sensores:
*   **Sensor óptico NIR:** Mide la reflectancia/absorción de clorofila-a.
*   **Sensor óptico de turbidez:** Cuantifica los sedimentos en suspensión.
*   **Sensor de temperatura:** Evalúa el riesgo térmico del agua.

### Funcionalidades del Software
*   Lectura analógica filtrada mediante ADC.
*   Persistencia de parámetros y calibración en memoria NVS.
*   Pantalla OLED SSD1306.
*   Conectividad Wi-Fi (modo cliente STA y modo AP de rescate con servidor web HTTP).
*   Envío de telemetría vía **MQTT** a **ThingsBoard**.
*   Control bidireccional con Atributos Compartidos.
*   Reglas de alerta simples y complejas con notificaciones automáticas por Telegram.
*   Políticas de ahorro energético (Modem Sleep).

## 🧪 Protocolo de Validación Experimental
Para validar el sistema sin incertidumbres de campo, se utiliza un protocolo con 4 muestras preparadas en laboratorio:

1.  **Muestra A (Agua destilada / limpia):** Establece el valor de calibración "Zero Base".
2.  **Muestra B (Agua con sedimento/tierra):** Presenta alta turbidez pero nula concentración algal. Valida que el algoritmo de corrección resta la turbidez y no genera falsos positivos de clorofila.
3.  **Muestra C (Agua con baja concentración de microalgas):** Muestra de estanque o disolución algal diluida. Valida la sensibilidad del sensor NIR ante concentraciones iniciales.
4.  **Muestra D (Agua con alta densidad de microalgas):** Cultivo concentrado. Valida la detección de floración algal y el disparo del motor de reglas de ThingsBoard.

---

