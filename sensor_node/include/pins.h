#pragma once
// ---- Pins confirmed from your LAB3 code (YoloUNO) ----
#define I2C_SDA   11      // Wire.begin(11, 12)
#define I2C_SCL   12
#define NEO_PIN   45      // on-board NeoPixel, 1 LED
#define LED_PIN   48      // on-board LED

// ---- TODO: fill in from the AIoT kit (read the port labels / pins_arduino.h) ----
// Use -1 while a sensor is not wired: the firmware then sends -1 for that field.
#define LIGHT_PIN -1      // analog light sensor (ADC1 pin recommended: ADC2 conflicts with Wi-Fi)
#define TRIG_PIN  -1      // ultrasonic trigger (if the kit has one)
#define ECHO_PIN  -1      // ultrasonic echo (5 V module? use a divider unless the module is 3.3 V)

#define SAMPLE_PERIOD_MS 2000   // gateway averages 10 samples = 20 s window (LAB4 Ex.1)
#define EMA_ALPHA        0.2f   // LAB3 Ex.5
