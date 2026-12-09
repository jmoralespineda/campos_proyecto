# Guía Dummie — Medidor de Humedad de Café (ESP32-C6 + OLED + LMC555)

Esta guía resume **qué se montó en el proyecto** y **qué debes conectar y hacer paso a paso** usando tu **ESP32-C6** y tu pantalla OLED **GME12864-42**, desde hoy hasta cuando armes el oscilador LMC555.

> 💡 **¿Por qué cambiaron los pines respecto a los apuntes del ESP32 clásico?**  
> En la **ESP32-C6**, los pines `GPIO25` y `GPIO27` del ESP32 clásico **no se pueden usar** (esa zona está conectada a la memoria flash interna o no existe en las placas C6). Por eso el código ya quedó adaptado a pines **100% seguros** y presentes en cualquier ESP32-C6 (DevKitC-1, SuperMini, etc.): **`GPIO6`, `GPIO7`, `GPIO2` y `GPIO3`**.

---

## 1. ¿Qué se montó en el código?

Todo el proyecto ya quedó compilado para **ESP32-C6** en **ESP-IDF v6.0**, sin librerías externas:

- `main/oled_ssd1306.h` y `main/oled_ssd1306.c`: controlador propio para tu pantalla OLED **GME12864-42** (128×64, I2C, chip SSD1315/SSD1306). Escanea automáticamente la dirección I2C (`0x3C` o `0x3D`) y dibuja texto normal y grande.
- `main/main.c`: programa principal para las 3 etapas:
  1. Escanea el bus I2C en **`GPIO6` (SDA)** y **`GPIO7` (SCL)** y detecta tu OLED automáticamente.
  2. Al encender, muestra por 2,5 segundos la pantalla de prueba **`MEDIDOR DE HUMEDAD` / `OLED GME12864 OK`**.
  3. Activa el contador por hardware **PCNT** de la ESP32-C6 en **`GPIO2`** (cuenta flancos de subida por hardware, listo tanto para ~180 Hz como para varios kHz después).
  4. Muestra en tiempo real en la OLED y en el Monitor Serial la frecuencia en **Hz** (o **kHz**) y el estado (`Sin senal`, `Oscilador OK` o `Senal activa`).
  5. **Extra para probar HOY sin LMC555:** genera una señal cuadrada de prueba de **180 Hz** en **`GPIO3`**. Si no conectas nada a `GPIO3`, no afecta en nada; si lo puenteas a `GPIO2`, pruebas el medidor hoy mismo.

---

## 2. Qué hacer HOY (Etapa 1: solo ESP32-C6 + OLED GME12864-42)

### A. Conectar la pantalla OLED (con la ESP32-C6 DESCONECTADA del USB)

> ⚠️ **OJO antes de conectar:** revisa las letras impresas en tu módulo `GME12864-42`. Muchas placas traen `GND` primero y `VCC` segundo. **Guíate siempre por el nombre impreso en cada pin, nunca por el orden físico.** Invertir `VCC` y `GND` puede dañar la pantalla.

| Pin en la OLED (`GME12864-42`) | Pin en la ESP32-C6 |
| :---: | :---: |
| **VCC** | **3V3** |
| **GND** | **GND** |
| **SDA** | **GPIO6** |
| **SCL** | **GPIO7** |

### B. Subir el programa a la ESP32-C6 (desde VS Code con ESP-IDF)

1. Conecta la ESP32-C6 al computador con un cable **USB-C de datos**.
   - *Nota:* si tu placa es **DevKitC-1** y tiene dos puertos USB-C (`UART` y `USB`), conéctala preferiblemente al puerto **`UART`** (o al `USB`, ambos funcionan; en tu VS Code ya quedó configurado **`COM3`** y target **`esp32c6`**).
2. En la barra inferior de VS Code (extensión **ESP-IDF**), verifica:
   - Target: **`esp32c6`**
   - Puerto: tu **`COM`** (por ejemplo `COM3`)
3. Presiona **Build, Flash and Monitor** (el ícono de la llamita 🔥 o `Ctrl+E D`).
   - *Tip:* si se queda diciendo `Connecting...`, mantén presionado el botón **`BOOT`** (GPIO9), toca un instante **`RST`**, y suelta **`BOOT`**.

### C. ¿Qué debe pasar en tu pantalla?

1. Al arrancar verás por ~2,5 segundos:
   ```text
   MEDIDOR DE HUMEDAD
   ------------------
   OLED GME12864 OK
   OLED I2C: 0x3C
   Iniciando PCNT...
   ```
2. Luego pasará a la pantalla de medición:
   ```text
   MEDIDOR DE CAFE
   ------------------
   0 Hz
   Frec: 0.0 Hz
   Estado: Sin senal
   ```
   Si ves eso, **la Etapa 1 está 100% lista**.

---

## 3. Truco opcional para probar TODO hoy (sin el LMC555)

Como el código genera 180 Hz de prueba en `GPIO3` (justo al lado de `GPIO2`), puedes validar el contador de frecuencia hoy mismo:

1. Conecta **un solo cable puente** así:
   ```text
   ESP32-C6 GPIO3  ────────►  ESP32-C6 GPIO2
   ```
2. Mira la OLED (tarda 1 segundo en actualizar):
   ```text
   MEDIDOR DE CAFE
   ------------------
   180 Hz
   Frec: 180.0 Hz
   Estado: Oscilador OK
   ```
3. Cuando quites ese cable, volverá a `0 Hz` / `Estado: Sin senal`.

> ⚠️ **Recuerda quitar este puente `GPIO3 → GPIO2` antes de conectar el LMC555 real.**

---

## 4. Etapa 2 — Cómo armar el oscilador LMC555 (cuando tengas los componentes)

### Lista de componentes
- 1 × integrado **LMC555** (versión CMOS, funciona a 3,3 V)
- 1 × resistencia **RA = 200 kΩ**
- 1 × resistencia **RB = 300 kΩ**
- 2 × capacitores de **10 nF** (uno de prueba de oscilación y otro para el pin 5)
- 1 × capacitor de **100 nF** de desacoplamiento (**pendiente por conseguir**, va pegado entre pines 8 y 1)
- 1 × resistencia de **1 kΩ** (para conectar la salida a la ESP32-C6 en la Etapa 3)
- Protoboard y cables jumper

### Cómo identificar los pines del LMC555 (visto desde arriba)

Busca la **muesca** (media luna) o el **puntito** en un extremo del chip: el **Pin 1** está a la izquierda de la muesca y se numeran en forma de **U**:

```text
          ┌───∪───┐
   GND  1 │●      │ 8  VCC (3,3 V)
  TRIG  2 │       │ 7  DIS
   OUT  3 │LMC555 │ 6  THRS
 RESET  4 │       │ 5  CV
          └───────┘
```

### Tabla de conexiones del LMC555 (armar SIN energía)

| Pin LMC555 | Nombre | A dónde va conectado |
| :---: | :---: | :--- |
| **1** | GND | Tierra (`GND` común con la ESP32-C6) |
| **2** | TRIG | Unido con un puente al **Pin 6** |
| **3** | OUT | **Salida de pulsos** (en Etapa 3 va a `GPIO2` a través de `1 kΩ`) |
| **4** | RESET | **3,3 V** (mismo `3V3` de la ESP32-C6) |
| **5** | CV | Capacitor de **10 nF** hacia **GND** |
| **6** | THRS | Unido al **Pin 2** |
| **7** | DIS | Punto donde se unen **RA** y **RB** |
| **8** | VCC | **3,3 V** (mismo `3V3` de la ESP32-C6) |

### Dónde van las resistencias y capacitores

```text
  3,3 V
    │
    ├──► Pin 8 (VCC) y Pin 4 (RESET)
    │    (colocar capacitor de 100 nF entre Pin 8 y Pin 1, lo más cerca del chip)
    │
   [RA = 200 kΩ]
    │
    ├──► Pin 7 (DIS)
    │
   [RB = 300 kΩ]
    │
    ├──► Unión de Pin 2 (TRIG) y Pin 6 (THRS)
    │
  [C = 10 nF]  (capacitor de prueba; luego será la cámara de café)
    │
   GND (Pin 1)
```

- **Antes de energizar:** revisa con multímetro en continuidad que **no haya corto entre `3V3` y `GND`**.
- **Al energizar:** mide entre Pin 8 y Pin 1 y confirma **~3,3 V**.
- **Frecuencia esperada:**
  $$f = \frac{1}{0.693 \cdot (R_A + 2 R_B) \cdot C} \approx 180\text{ Hz}$$
  *(En la práctica, por tolerancia de resistencias y capacitores, cualquier valor estable entre **150 Hz y 210 Hz** es totalmente normal).*

---

## 5. Etapa 3 — Conectar el LMC555 a la ESP32-C6

1. **Desconecta el USB** de la ESP32-C6.
2. Si pusiste el cable de prueba `GPIO3 → GPIO2`, **quítalo**.
3. Asegúrate de que el LMC555 y la ESP32-C6 compartan **`3V3`** y **`GND`**.
4. Conecta la salida del oscilador así:
   ```text
   LMC555 Pin 3 (OUT)  ──►  [Resistencia 1 kΩ]  ──►  ESP32-C6 GPIO2
   ```
5. **IMPORTANTE:** **NO** conectes la resistencia antigua de `1,5 kΩ` entre la señal y GND (con el LMC555 a 3,3 V tumbaría demasiado el voltaje de los pulsos).
6. Vuelve a conectar el USB de la ESP32-C6.

**Resultado esperado en la OLED:**
```text
MEDIDOR DE CAFE
------------------
180 Hz
Frec: 180.0 Hz
Estado: Oscilador OK
```
*(No tiene que dar 180 exacto, lo importante es que el número sea cercano y se mantenga estable).*

---

## 6. Resumen rápido de pines usados en la ESP32-C6

| Pin ESP32-C6 | Función |
| :---: | :--- |
| **3V3** | Alimentación OLED y LMC555 |
| **GND** | Tierra común OLED y LMC555 |
| **GPIO6** | OLED `SDA` (I2C datos) |
| **GPIO7** | OLED `SCL` (I2C reloj) |
| **GPIO2** | Entrada de pulsos del LMC555 (vía resistencia `1 kΩ`) |
| **GPIO3** | Salida opcional de prueba `180 Hz` (puentear a `GPIO2` solo para test sin 555) |

> **Pines a evitar en ESP32-C6:** `GPIO8`/`GPIO9`/`GPIO15` (arranque/BOOT/LED), `GPIO12`/`GPIO13` (USB nativo), `GPIO16`/`GPIO17` (UART0) y `GPIO24`–`GPIO30` (flash interna).

---

## 7. Cuando pases a la cámara capacitiva de café (frecuencias en kHz)

El código ya usa **PCNT por hardware** con acumulación automática de desbordes, así que **no tienes que reescribir el contador**. Solo abre `main/main.c` y cambia estas líneas arriba del archivo:

1. Cambia la ventana de medición de 1 segundo a 10 ms:
   ```c
   #define MEASURE_WINDOW_MS    10
   ```
2. Opcionalmente apaga el oscilador de prueba interno:
   ```c
   #define ENABLE_TEST_OSC      0
   ```
3. Recompila y flashea. La OLED cambiará automáticamente a formato **`kHz`** cuando la frecuencia supere `1000 Hz`.

---

## 8. Solución rápida de problemas

| Problema | Qué revisar |
| :--- | :--- |
| **No aparece puerto COM en Windows** | Prueba otro cable USB-C (muchos son solo de carga). Si tu C6 tiene dos USB-C (`UART` y `USB`), prueba el otro puerto. |
| **La OLED no enciende nada** | Abre el Monitor Serial: el programa imprime el escaneo I2C. Si dice *"No se encontro ningun dispositivo I2C"*, revisa que `SDA=GPIO6`, `SCL=GPIO7`, `VCC=3V3`, `GND=GND` y que no estén intercambiados `SDA` y `SCL`. |
| **No sale nada en el Monitor Serial** | Si conectaste por el puerto `USB` nativo (en lugar de `UART`), revisa que el puerto `COM` seleccionado sea el de ese cable; si usas DevKitC-1, el puerto `UART` imprime siempre por defecto. |
| **Se ve texto corrido o basura en un borde** | Significaría que el módulo trae chip `SH1106` en vez de `SSD1315/SSD1306`; avísame y ajustamos el desplazamiento de 2 columnas en `oled_ssd1306.c`. |
| **Siempre marca `0 Hz` con el LMC555 conectado** | Verifica: (1) que el LMC555 y la ESP32-C6 compartan **`GND`**, (2) que Pin 4 (`RESET`) y Pin 8 (`VCC`) tengan **3,3 V**, (3) que Pin 2 y Pin 6 estén unidos, y (4) que la salida entre al **`GPIO2`** con la resistencia de `1 kΩ`. |
| **El valor salta mucho o marca ruido** | Coloca el capacitor de **100 nF** bien pegado entre Pin 8 y Pin 1 del LMC555 y acorta los cables en la protoboard. |
