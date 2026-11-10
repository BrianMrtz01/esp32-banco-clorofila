# Banco-de-Pruebas-de-clorofila-y-Eutrofizaci-n-con-ESP32

Este proyecto está desarrollado por Iván, Brian, Daniel y Eduardo
# 🌊 Banco de Pruebas IoT: Detección Temprana de Clorofila y Prevención de Eutrofización

## 📝 Descripción del Proyecto
Este proyecto consiste en el desarrollo de un banco de pruebas de laboratorio y estación de análisis de muestras de agua basado en el microcontrolador ESP32. Su objetivo principal es la monitorización continua e *in situ* de los niveles de clorofila-a en masas de agua dulce (ríos, embalses, estanques y lagos) para predecir y prevenir procesos de eutrofización y anoxia[cite: 1].

Para superar las incertidumbres asociadas a la dispersión de luz por sedimentos y aislar el entorno de medida, la estructura del proyecto consiste en un banco de ensayos con cubeta de medición opaca controlada[cite: 1]. 

## 🔬 Fundamentos Científicos y Corrección Óptica
La clorofila-a presenta un pico característico de reflectancia y absorción óptica en el espectro del Infrarrojo Cercano (NIR, ~660 nm - 850 nm)[cite: 1]. Sin embargo, los sedimentos y partículas de tierra en suspensión (turbidez) generan una dispersión óptica en esa misma banda que puede producir falsos positivos[cite: 1].

Para resolver esta limitación, el firmware del ESP32 implementa una fórmula de corrección diferencial en tiempo real[cite: 2]:

> **Índice Clorofila Corregido = Lectura NIR - (k * Lectura Turbidez)**[cite: 2]

Donde *k* es un factor de ponderación calibrado que resta la opacidad provocada por sedimentos inorgánicos, aislando la respuesta espectral exclusiva de la biomasa vegetal[cite: 2].

Además, el sistema monitoriza la temperatura, ya que la tasa de duplicación algal se acelera notablemente a partir de los 20-22°C[cite: 2]. El sensor sumergible permite predecir el riesgo inminente de floración algal[cite: 2].

## ⚙️ Características Técnicas y Firmware
El firmware se desarrolla sobre el entorno **ESP-IDF** utilizando el sistema operativo en tiempo real **FreeRTOS**[cite: 1].

### Sensores Integrados
El sistema integra una combinación de tres sensores[cite: 1]:
*   **Sensor óptico NIR:** Mide la reflectancia/absorción de clorofila-a[cite: 1].
*   **Sensor óptico de turbidez:** Cuantifica los sedimentos en suspensión[cite: 1].
*   **Sensor de temperatura:** Evalúa el riesgo térmico del agua[cite: 2].

### Funcionalidades del Software
*   Lectura analógica filtrada mediante ADC[cite: 1].
*   Persistencia de parámetros y calibración en memoria NVS[cite: 1].
*   Pantalla OLED SSD1306[cite: 1].
*   Conectividad Wi-Fi (modo cliente STA y modo AP de rescate con servidor web HTTP)[cite: 1].
*   Envío de telemetría vía **MQTT** a **ThingsBoard**[cite: 1].
*   Control bidireccional con Atributos Compartidos[cite: 1].
*   Reglas de alerta simples y complejas con notificaciones automáticas por Telegram[cite: 1].
*   Políticas de ahorro energético (Modem Sleep)[cite: 1].

## 🧪 Protocolo de Validación Experimental
Para validar el sistema sin incertidumbres de campo, se utiliza un protocolo con 4 muestras preparadas en laboratorio[cite: 2]:

1.  **Muestra A (Agua destilada / limpia):** Establece el valor de calibración "Zero Base"[cite: 2].
2.  **Muestra B (Agua con sedimento/tierra):** Presenta alta turbidez pero nula concentración algal. Valida que el algoritmo de corrección resta la turbidez y no genera falsos positivos de clorofila[cite: 2].
3.  **Muestra C (Agua con baja concentración de microalgas):** Muestra de estanque o disolución algal diluida. Valida la sensibilidad del sensor NIR ante concentraciones iniciales[cite: 2].
4.  **Muestra D (Agua con alta densidad de microalgas):** Cultivo concentrado. Valida la detección de floración algal y el disparo del motor de reglas de ThingsBoard[cite: 2].

---
*Desarrollado por Edu.*
