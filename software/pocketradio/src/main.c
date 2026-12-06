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
// Description:
// ------------
// Firmware for the FM Pocket Radio. The ATtiny controls the RDA5807MP FM tuner and
// the SSD1306 128x64 OLED via the hardware I2C (TWI). The display shows the RDS
// station name, the frequency in large 7-segment digits, the signal strength, the
// volume and the battery state. As the radio has only one speaker, the tuner is set
// to mono, which also reduces the noise of weak stations. Since the ATtiny has only
// 256 bytes of RAM, the OLED is driven without a screen buffer: each screen element
// is written directly to the display RAM, and only when its content has changed.
// Frequency and volume are saved to the EEPROM a few seconds after the last change
// and restored at the next power-on.
//
// To keep the current consumption of the microcontroller low, it runs at a low clock
// frequency and spends most of the time in power-down sleep mode. The periodic
// interrupt timer (PIT) of the RTC, clocked by the internal 32kHz ultra low-power
// oscillator, wakes it up every 31ms. Then the buttons are checked, the status and
// RDS data of the tuner are read and the display is updated if necessary. Sampling
// the buttons only every 31ms also debounces them.
//
// The user interface follows the CH32V003 version of the FM radio:
// https://github.com/wagiminator/CH32V003-FM-Receiver
//
// Wiring:
// -------
//                           +-\/-+
//                     Vdd  1|°   |8  GND
//  CH+ button --- TXD PA6  2|    |7  PA3 AIN3 -------- VOL+ button
// VOL- button --- RXD PA7  3|    |6  PA0 AIN0 UPDI --- UPDI
//     I2C SDA --- SDA PA1  4|    |5  PA2 AIN2 SCL ---- I2C SCL
//                           +----+
//
// Operating Instructions:
// -----------------------
// - CH+  short press: seek next station upwards.
// - CH+  long press:  seek next station downwards.
// - VOL+ / VOL-:      change volume (0..15, hold for auto-repeat, 0 = muted).
// - The battery symbol turns into a warning symbol when the battery is weak.
//
// Compilation Instructions:
// -------------------------
// - Adjust the settings in config.h if necessary.
// - Make sure GCC toolchain (gcc-avr, avr-libc) and Python3 with tinyupdi (via pip)
//   are installed. If necessary, a driver for the USB-to-serial converter used by the
//   SerialUPDI programmer must be installed.
// - Connect the SerialUPDI programmer (3.3V!) to the UPDI header of the board.
// - Run 'make flash'.


// ===================================================================================
// Libraries, Definitions and Macros
// ===================================================================================
#include "config.h"                     // user configuration
#include "system.h"                     // system functions
#include "gpio.h"                       // GPIO and ADC functions
#include "i2c.h"                        // hardware I2C functions
#include "ssd1306_txt.h"                // OLED text functions
#include "rda5807.h"                    // RDA5807 tuner functions

// Checks
_Static_assert(sizeof(UI_NAME) == 9, "UI_NAME must have exactly 8 characters");

// Time base: PIT wakes up the MCU every 32 cycles of the 1024Hz RTC clock (31.25ms)
#define TICKS(ms)       ((uint8_t)((ms) * 32UL / 1000))   // milliseconds -> ticks

// Settings in EEPROM: one word with channel (bits 0-9) and volume (bits 12-15).
// The EEPROM is mapped into the data space, erased cells read as 0xFF (= invalid).
#define EE_SETTINGS     (*(volatile uint16_t*)(EEPROM_START + 6))

// Battery thresholds as raw ADC values (1.5V reference measured against VDD)
#define BAT_RAW_WEAK    (1536000UL / (BAT_WEAK_MV))       // VDD below BAT_WEAK_MV
#define BAT_RAW_OK      (1536000UL / ((BAT_WEAK_MV) + 50)) // 50mV hysteresis
#define BAT_RAW_EMPTY   (1536000UL / (BAT_EMPTY_MV))      // VDD below BAT_EMPTY_MV

// Screen layout (x in pixels, y in 8-pixel pages)
#define NAME_X          0               // station name, 10x16 font, pages 0-1
#define BAT_X           121             // battery symbol, 7x16, pages 0-1
#define FREQ_X          0               // frequency, 13x32 digits, pages 2-5
#define ANT_X           84              // antenna symbol, page 2
#define SIG_X           94              // signal strength bar, page 2
#define SIG_W           34
#define MHZ_X           92              // "MHz", 10x16 font, pages 4-5
#define VOL_X           50              // volume bar, page 7
#define VOL_W           78

// ===================================================================================
// Symbols (two pages high: first all bytes of the upper page, then the lower page)
// ===================================================================================
const uint8_t BAT_OK[] = {                      // full battery, 7x16 pixels
  0xF8, 0xE8, 0xEE, 0xEE, 0xEE, 0xE8, 0xF8,
  0x7F, 0x5F, 0x5F, 0x5F, 0x5F, 0x5F, 0x7F
};

const uint8_t BAT_WEAK[] = {                    // empty battery, 7x16 pixels
  0xF8, 0x08, 0x0E, 0x0E, 0x0E, 0x08, 0xF8,
  0x7F, 0x58, 0x58, 0x58, 0x58, 0x58, 0x7F
};

const uint8_t ANTENNA[] = {                     // antenna, 7x8 pixels
  0x02, 0x04, 0x08, 0xFE, 0x08, 0x04, 0x02
};

// ===================================================================================
// 13x32 Pixel 7-Segment Digits
// ===================================================================================
// The digits have the same shape as the 13x32 segment font of the OLED library, but
// they are assembled from their segments at runtime, which saves 300 bytes of flash.
// Each digit is 13 columns wide and 4 pages high. Columns 0-2 hold the left vertical
// segments, columns 10-12 the mirrored right ones, columns 3-9 only the horizontal
// segments.

// Segments of digits 0-9 (bit 0..6 = segment a..g)
const uint8_t SEG_DIGIT[] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x27, 0x7F, 0x6F};

// Segments per page: horizontal, left vertical, right vertical
const uint8_t SEG_PAGE[] = {
  0x01, 0x20, 0x02,                             // page 0: a, f, b
  0x40, 0x20, 0x02,                             // page 1: g, f, b
  0x40, 0x10, 0x04,                             // page 2: g, e, c
  0x08, 0x10, 0x04                              // page 3: d, e, c
};

// Column bytes of the horizontal (first 16 bytes) and vertical segments (last 16
// bytes) per page, each for outer column 0, 1, 2 and the middle columns
const uint8_t SEG_BYTES[] = {
  0x00, 0x01, 0x03, 0x07,   0x00, 0x00, 0x80, 0xC0,   // horizontal, page 0 and 1
  0x00, 0x00, 0x00, 0x01,   0x00, 0x40, 0x60, 0x70,   // horizontal, page 2 and 3
  0xFC, 0xF8, 0xF0, 0x00,   0x7F, 0x3F, 0x1F, 0x00,   // vertical,   page 0 and 1
  0xFF, 0xFE, 0xFC, 0x00,   0x1F, 0x0F, 0x07, 0x00    // vertical,   page 2 and 3
};

// Column type of the 13 columns of a digit: bits 0-1: column index in SEG_BYTES,
// bit 2: right side
const uint8_t SEG_COL[] = {0, 1, 2, 3, 3, 3, 3, 3, 3, 3, 6, 5, 4};

// ===================================================================================
// User Interface Functions
// ===================================================================================

// Draw a framed bar graph at cursor position with width w and level filled columns.
// Seg > 0 divides the filling into segments of 4 pixels with 1 pixel gap.
// Shift moves the 7-pixel high graph down within the page.
void UI_drawBar(uint8_t w, uint8_t level, uint8_t seg, uint8_t shift) {
  uint8_t cnt = 0;                              // segment column counter
  I2C_start(OLED_ADDR << 1);                    // start transmission to OLED
  I2C_write(OLED_DAT_MODE);                     // set data mode
  for(uint8_t i=0; i<w; i++) {
    uint8_t b = 0x41;                           // top and bottom frame
    if((i == 0) || (i == w - 1)) b = 0x7F;      // left and right frame
    else if(i > 1) {                            // inside the frame:
      if((i - 2 < level) && !(seg && (cnt == 4))) b = 0x5D; // filling
      if(++cnt > 4) cnt = 0;
    }
    I2C_write(b << shift);                      // send byte
  }
  I2C_stop();                                   // stop transmission
}

// Draw station name (8 characters) with 10x16 font
void UI_drawName(char* str) {
  OLED_cursor(NAME_X, 0);
  OLED_textsize(2);
  OLED_print(str);
  OLED_textsize(0);
}

// Draw frequency (in 100kHz) as "ddd.d" with 13x32 7-segment digits (70x32 pixels).
// Each page is sent as one stream of 70 columns: three digits with 3 columns space
// each (x = 0..47), the point (x = 48..50) and the last digit (x = 54..66).
void UI_drawFreq(uint16_t freq) {
  static const uint16_t DIVIDER[] = {1000, 100, 10, 1};
  uint8_t seg[4];

  // Convert frequency into the segments of the four digits
  for(uint8_t i=0; i<4; i++) {
    uint8_t digit = 0;
    while(freq >= DIVIDER[i]) {                 // BCD conversion by subtraction
      freq -= DIVIDER[i];
      digit++;
    }
    seg[i] = SEG_DIGIT[digit];
  }
  if(seg[0] == SEG_DIGIT[0]) seg[0] = 0;        // no leading zero

  // Draw the digits page by page
  for(uint8_t page=0; page<4; page++) {
    const uint8_t* mask  = &SEG_PAGE[page * 3]; // segments on this page
    const uint8_t* bytes = &SEG_BYTES[page << 2]; // column bytes on this page
    OLED_cursor(FREQ_X, page + 2);
    I2C_start(OLED_ADDR << 1);                  // start transmission to OLED
    I2C_write(OLED_DAT_MODE);                   // set data mode
    for(uint8_t x=0; x<70; x++) {
      uint8_t col = x & 15, i = x >> 4, b = 0;  // column and digit
      if(x >= 48) {                             // point and last digit
        col = x - 54; i = 3;
        if((x < 51) && (page == 3)) b = 0x70;   // draw point
      }
      if(col < 13) {                            // inside a digit?
        uint8_t t = SEG_COL[col];               // column type
        if(seg[i] & mask[0]) b = bytes[t & 3];  // horizontal segment
        if(seg[i] & mask[1 + (t >> 2)]) b |= bytes[(t & 3) + 16]; // vertical segment
      }
      I2C_write(b);
    }
    I2C_stop();                                 // stop transmission
  }
}

// Draw volume bar (empty bar = muted)
void UI_drawVolume(uint8_t vol) {
  OLED_cursor(VOL_X, 7);
  UI_drawBar(VOL_W, vol * 5, 1, 0);
}

// Draw signal strength bar (RSSI / 2)
void UI_drawSignal(uint8_t level) {
  if(level > 31) level = 31;                    // bar shows RSSI 0..62dBuV
  OLED_cursor(SIG_X, 2);
  UI_drawBar(SIG_W, level, 0, 1);
}

// Draw battery symbol
void UI_drawBattery(uint8_t weak) {
  OLED_cursor(BAT_X, 0);
  OLED_drawBitmap(weak ? BAT_WEAK : BAT_OK, 7, 2);
}

// Draw static screen elements
void UI_drawStatic(void) {
  OLED_clear();
  OLED_cursor(ANT_X, 2);
  OLED_drawBitmap(ANTENNA, 7, 1);
  OLED_cursor(0, 7);
  OLED_print("Volume:");
  OLED_cursor(MHZ_X, 4);
  OLED_textsize(2);
  OLED_print("MHz");
  OLED_textsize(0);
}

// ===================================================================================
// Periodic Interrupt Timer (PIT) Interrupt Service Routine
// ===================================================================================
// The PIT interrupt only wakes up the MCU from sleep. The naked ISR just clears the
// interrupt flag (ldi and sts do not change SREG).
ISR(RTC_PIT_vect, ISR_NAKED) {
  asm volatile(
    "push r24       \n"
    "ldi  r24, %0   \n"
    "sts  %1, r24   \n"
    "pop  r24       \n"
    "reti           \n"
    :: "M" (RTC_PI_bm), "n" (_SFR_MEM_ADDR(RTC_PITINTFLAGS))
  );
}

// ===================================================================================
// Main Function
// ===================================================================================
int main(void) {
  // Variables
  uint8_t  volume = RDA_INIT_VOL;               // current volume (0..15)
  uint16_t channel = DEFAULT_FREQ - 870;        // start channel
  uint8_t  now = 0;                             // time in ticks of 31.25ms
  uint8_t  seekdir = 0;                         // 0: tune, 1: seek up, 2: seek down
  uint8_t  chkey = 0, volkey = 0;               // button states
  uint8_t  chtime = 0, voltime = 0;             // button timers
  uint8_t  savetime = 0;                        // timer for saving settings
  uint8_t  weak = 0, empty = 0;                 // battery state
  char     name[9] = {0};                       // shown station name
  uint16_t shownfreq   = 0xFFFF;                // shown values (0xFF.. = redraw)
  uint8_t  shownsig    = 0xFF;
  uint8_t  shownvol    = 0xFF;
  uint8_t  shownbat    = 0xFF;

  // Setup
  CLK_init();                                   // set system clock frequency
  PIN_pullup(PIN_VOL_UP);                       // enable pullups for buttons
  PIN_pullup(PIN_CH_UP);
  PIN_pullup(PIN_VOL_DOWN);
  ADC_init();                                   // init ADC (VDD as reference)
  ADC_VREF_1V5();                               // select 1.5V internal reference
  ADC_input_VREF();                             // and measure it against VDD
  RTC_setLSI_1K();                              // RTC clock 1024Hz from OSCULP32K
  PIT_enable(32);                               // PIT period 32 cycles -> 31.25ms
  PIT_INT_enable();                             // enable PIT interrupt
  SLEEP_set_PDOWN();                            // sleep mode power-down
  INT_enable();                                 // enable global interrupts
  OLED_init();                                  // init I2C and OLED
  OLED_contrast(OLED_BRIGHTNESS);               // set OLED brightness
  UI_drawStatic();                              // draw static screen elements

  // Restore settings from EEPROM
  uint16_t settings = EE_SETTINGS;              // read settings word
  if((settings & 0x0FFF) <= 210) {              // valid channel (87.0 .. 108.0MHz)?
    channel = settings & 0x0FFF;
    volume  = settings >> 12;
  }

  // Start tuner
  RDA_write_regs[RDA_REG_2] |= 0x2000;          // force mono (device has one speaker)
  RDA_init();                                   // init RDA tuner
  RDA_setVolume(volume);                        // set volume
  RDA_mute(!volume);                            // volume 0 -> mute
  RDA_setChannel(channel);                      // tune to channel

  // Loop
  while(1) {
    RDA_updateStatus();                         // read tuner status and RDS data
    uint8_t tuning = RDA_isTuning ? 1 : 0;      // tuning or seeking in progress?

    // CH+ button: short press -> seek up, long press -> seek down
    if(!PIN_read(PIN_CH_UP)) {
      if(!chkey) {                              // button just pressed?
        chkey = 1; chtime = now;
      }
      else if((chkey == 1) && ((uint8_t)(now - chtime) >= TICKS(KEY_LONG))) {
        chkey = 2;                              // long press detected
        RDA_seekDown(); seekdir = 2; tuning = 1;
        savetime = now;
      }
    }
    else {
      if(chkey == 1) {                          // short press released?
        RDA_seekUp(); seekdir = 1; tuning = 1;
        savetime = now;
      }
      chkey = 0;
    }

    // VOL+/VOL- buttons with auto-repeat
    uint8_t vup = !PIN_read(PIN_VOL_UP);
    uint8_t vdn = !PIN_read(PIN_VOL_DOWN);
    if(vup || vdn) {
      if(!volkey || ((uint8_t)(now - voltime) >= (volkey == 1 ? TICKS(KEY_DELAY) : TICKS(KEY_REPEAT)))) {
        if(vup && (volume < 15)) volume++;
        if(vdn && volume) volume--;
        RDA_setVolume(volume);
        RDA_mute(!volume);
        volkey = volkey ? 2 : 1;                // first press or repeat
        voltime = now; savetime = now;
      }
    }
    else volkey = 0;

    // Station name: seek indicator, RDS name or default name
    char* str = RDA_stationName;
    if(tuning && seekdir) str = "<< Seek >>" + ((seekdir & 1) << 1); // " Seek >>" or "<< Seek "
    uint8_t blank = 1, changed = 0;
    for(uint8_t i=0; i<8; i++) if(str[i] != ' ') blank = 0;
    if(blank) str = UI_NAME;
    for(uint8_t i=0; i<8; i++) {
      char c = str[i];
      if((c < ' ') || (c > '~')) c = ' ';       // replace non-printable characters
      if(c != name[i]) {
        name[i] = c; changed = 1;
      }
    }
    if(changed) UI_drawName(name);

    // Frequency
    uint16_t freq = RDA_channel + 870;          // frequency in 100kHz
    if(freq != shownfreq) {
      shownfreq = freq;
      UI_drawFreq(freq);
    }

    // Signal strength (updated every 250ms, cleared while tuning)
    uint8_t sig = tuning ? 0 : (RDA_signalStrength >> 1);
    if((sig != shownsig) && (!sig || !(now & 7))) {
      shownsig = sig;
      UI_drawSignal(sig);
    }

    // Volume
    if(volume != shownvol) {
      shownvol = volume;
      UI_drawVolume(volume);
    }

    // Battery (checked every second)
    if(!(now & 31)) {
      uint16_t raw = ADC_read();                // raw = 1.5V * 1024 / VDD
      weak = raw > (weak ? BAT_RAW_OK : BAT_RAW_WEAK);  // weak with hysteresis
      if(weak != shownbat) {
        shownbat = weak;
        UI_drawBattery(weak);
      }
      if(raw <= BAT_RAW_EMPTY) empty = 0;       // battery empty for 3 seconds?
      else if(++empty >= 3) break;              // -> leave loop and switch off
    }

    // Save settings to EEPROM some time after the last change (only if changed)
    if(!tuning && ((uint8_t)(now - savetime) >= TICKS(SAVE_DELAY))) {
      savetime = now - TICKS(SAVE_DELAY);       // keep timer from wrapping around
      uint16_t settings = RDA_channel | ((uint16_t)volume << 12);
      if(EE_SETTINGS != settings) {             // write only if changed
        while(NVMCTRL.STATUS & NVMCTRL_EEBUSY_bm); // wait for last write to finish
        EE_SETTINGS = settings;                 // write word into page buffer
        _PROTECTED_WRITE_SPM(NVMCTRL.CTRLA, NVMCTRL_CMD_PAGEERASEWRITE_gc); // program it
      }
    }

    // Sleep until next PIT interrupt
    SLEEP_now();
    now++;
  }

  // Battery empty: switch off display and tuner, sleep forever
  OLED_display(0);                              // switch off display
  RDA_write_regs[RDA_REG_2] &= ~0x0001;         // clear tuner enable bit and write it
  RDA_mute(1);                                  // together with mute -> power down
  PIT_INT_disable();                            // no more wake-ups
  while(1) SLEEP_now();                         // sleep forever
}
