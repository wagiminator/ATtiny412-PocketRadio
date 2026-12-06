// ===================================================================================
// Project:   PocketRadio - FM Tuner with RDS based on ATtiny402/412 and RDA5807MP
// Version:   v2.0
// Year:      2026
// Author:    Stefan Wagner
// Github:    https://github.com/wagiminator
// EasyEDA:   https://easyeda.com/wagiminator
// License:   http://creativecommons.org/licenses/by-sa/3.0/
// ===================================================================================
//
// User configuration. The system clock (F_CPU) is set in the makefile.

#pragma once

// Pin assignments (I2C is fixed to SDA PA1, SCL PA2 by the hardware TWI)
#define PIN_VOL_UP      PA3           // VOL+ button (KEY1, active low)
#define PIN_CH_UP       PA6           // CH+  button (KEY2, active low)
#define PIN_VOL_DOWN    PA7           // VOL- button (KEY3, active low)

// Tuner defaults (used if the EEPROM holds no valid settings)
#define DEFAULT_FREQ    1026          // start frequency in 100kHz (1026 = 102.6MHz)
#define RDA_INIT_VOL    5             // start volume (0..15, 0 = muted)

// Display
#define OLED_BRIGHTNESS 96            // OLED contrast (0..255)
#define UI_NAME         "FM Radio"    // shown when no RDS name is received (8 chars!)

// Buttons (times in milliseconds, resolution 31ms)
#define KEY_LONG        600           // CH+ held this long -> seek downwards
#define KEY_DELAY       400           // VOL+/- held this long -> start auto-repeat
#define KEY_REPEAT      150           // VOL+/- auto-repeat interval

// Battery and settings
#define BAT_WEAK_MV     3200          // supply voltage (mV) below which battery is weak
#define BAT_EMPTY_MV    3000          // below this for 3s: display and tuner off
#define SAVE_DELAY      3000          // save settings this long after the last change
