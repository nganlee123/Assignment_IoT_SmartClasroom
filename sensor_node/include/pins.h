#pragma once
// ---- Pins confirmed from LAB3 code (YoloUNO) ----
#define I2C_SDA   11      // DHT20 on I2C: Wire.begin(11, 12)
#define I2C_SCL   12
#define NEO_PIN   45      // on-board NeoPixel, 1 LED

#ifndef LED2_RGB_PIN
#define LED2_RGB_PIN 4    // A3 on Yolo UNO, external OhStem 4 LED RGB module
#endif

// ---- Sensors on the Grove ports: SET THESE FOR YOUR KIT ----
// Either edit the defaults below or pass -DLIGHT_PIN=4 ... in platformio.ini build_flags.
// -1 = not wired: the firmware then reports "sensor absent" (FLAG_LIGHT / FLAG_DIST cleared) and the
// gateway shows "no sensor" instead of inventing values.
//
//  LIGHT_PIN : analog output (AO) of the photoresistor module. MUST be an ADC1 pin (GPIO1..GPIO10):
//              ADC2 (GPIO11..20) cannot be read while Wi-Fi / ESP-NOW is running.
//  TRIG_PIN  : OhStem ultrasonic V3 TRIGGER (any free GPIO, output)
//  ECHO_PIN  : OhStem ultrasonic V3 ECHO   (any free GPIO, input). The module is a 3.3 V part
//              (product page: "Dien ap hoat dong 3.3V"), so its Echo is 3.3 V logic: no divider needed,
//              but check that the Grove port really supplies 3.3 V to VCC.
#ifndef LIGHT_PIN
#define LIGHT_PIN 1  // Cổng A1-A0
#endif
#ifndef TRIG_PIN
#define TRIG_PIN  6  // Cổng D4-D3
#endif
#ifndef ECHO_PIN
#define ECHO_PIN  7  // Cổng D4-D3
#endif

static_assert(LED2_RGB_PIN != I2C_SDA && LED2_RGB_PIN != I2C_SCL && LED2_RGB_PIN != NEO_PIN &&
              LED2_RGB_PIN != LIGHT_PIN && LED2_RGB_PIN != TRIG_PIN && LED2_RGB_PIN != ECHO_PIN,
              "LED2_RGB_PIN conflicts with a sensor or the onboard NeoPixel");

#if LIGHT_PIN >= 11 && LIGHT_PIN <= 20
#error "LIGHT_PIN is on ADC2 (GPIO11..20): it does not work together with Wi-Fi/ESP-NOW. Use GPIO1..10."
#endif
#if LIGHT_PIN < 0
#warning "LIGHT_PIN not set (-1): light sensor disabled. Set it in pins.h or with -DLIGHT_PIN=<gpio>."
#endif
#if TRIG_PIN < 0 || ECHO_PIN < 0
#warning "TRIG_PIN/ECHO_PIN not set (-1): distance sensor disabled. Set both in pins.h or with -D flags."
#endif

// ---- timing ----
#define SAMPLE_PERIOD_MS   2000   // one SensorPacket per window; the gateway averages 10 of them = 20 s
#define EMA_ALPHA          0.5f   // temp/hum filter on the node. Was 0.2: with the gateway's 10-sample
                                  // average that stacked to a 30-40 s step response (too slow to demo).

// ---- distance: fast sampling inside each window, then median + minimum are sent ----
#define DIST_SAMPLE_MS     250    // one distance sample every 250 ms (8 per window)
#define DIST_PINGS         3      // each sample = median of 3 pings
#define DIST_PING_GAP_MS   30     // gap between pings so echoes do not overlap
#define ECHO_TIMEOUT_US    25000  // ~4.3 m round trip
#define DIST_MIN_CM        3.0f   // module range 3..200 cm (product page lists 200 cm in the text and
#define DIST_MAX_CM        200.0f // 400 cm in the table: stay conservative, measure it yourself)

#define LIGHT_OVERSAMPLE   8      // ADC reads averaged per packet (ESP32 ADC is noisy)
