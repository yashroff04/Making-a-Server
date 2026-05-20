#pragma once

// Seeed XIAO ESP32-S3 pin assignments.
// XIAO label -> GPIO mapping (per Seeed datasheet).

// I2C bus for DHT20 (uses default Wire on XIAO S3: SDA=GPIO5/D4, SCL=GPIO6/D5)
#define PIN_I2C_SDA       5   // D4
#define PIN_I2C_SCL       6   // D5

#define PIN_BUTTON        2   // D1, INPUT_PULLUP, active LOW
#define PIN_BUZZER        4   // D3 / A3, passive buzzer via ledc PWM
#define PIN_NEOPIXEL      1   // D0, WS2812 data line

#define NUM_PIXELS        30
#define LED_DEFAULT_BRIGHTNESS  64   // ~25% — keep low; full white on 30px ~1.8A

#define BUTTON_DEBOUNCE_MS  30

// ledc channels (XIAO S3 has 8 channels available)
#define BUZZER_LEDC_CHANNEL  0
#define BUZZER_LEDC_RES_BITS 10
