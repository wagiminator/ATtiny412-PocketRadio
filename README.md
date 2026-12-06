# FM Pocket Radio with RDS
PocketRadio is an ATtiny402/412 controlled FM radio with RDS (RDA5807MP), an integrated audio amplifier (TC8871 or XPT8871), a LiPo battery charger (MCP73831 or TP4054), an OLED display (SSD1306) and three buttons. You can directly connect a protected 3.7V LiPo battery, a 3W / 4Ω speaker and an FM antenna.

- Project Video (YouTube): https://youtu.be/-taygMlm8Ls
- Design Files (EasyEDA): https://easyeda.com/wagiminator/attiny412-pocket-radio
- Review on Megazoid's Hut (YouTube): https://youtu.be/HVwsa0pgvS4

![pic2.jpg](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_pic2.jpg)

# Hardware
## Schematic
![wiring.png](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_wiring.png)

## RDA5807MP FM Radio Tuner IC
The low-cost RDA5807MP is a single-chip broadcast FM stereo radio tuner with fully integrated synthesizer, IF selectivity, RDS/RBDS and MPX decoder. The tuner uses the CMOS process, support multi-interface and require the least external component. All these make it very suitable for portable devices. The RDA5807MP is controlled by the ATtiny via I²C.

## TC8871 Audio Amplifier IC
The TC8871 is an FM-free, Class AB/Class D selectable power amplifier. When the working voltage is 5V, the maximum driving power is 5W (2Ω, BTL load, THD>10%). The application circuit of TC8871 is simple, only a few peripheral devices are needed, and the feedback resistor is integrated; the output does not need an external coupling capacitor or a power-up capacity and buffer network.
The amplification can be selected via the value of the resistors R3 and R4 (Gain = 2 * 100kΩ / (10kΩ + R3), R4 respectively), which determines the maximum volume. Keep in mind that the resistors together with the coupling capacitors C3 and C4 form a high-pass filter whose cut-off frequency is determined using the following formula: f = 1 / (2 * π * R3 * C3), R4 and C4 respectively.

## MCP73831 Li-Ion Battery Charger IC
For battery charging the MCP73831 is used. The MCP73831 is a highly advanced linear charge management controller for use in space-limited, cost-sensitive applications. It employs a constant-current/constant-voltage charge algorithm with selectable preconditioning and charge termination. The constant current value is set with one external resistor (I = 1000V / R6). Charging is done via the built-in USB-C connector. The MCP73831 can be replaced by the much cheaper TP4054.

## ME6209 Voltage Regulator
The ME6209A33 is a 3.3V positive voltage output, three–pin regulator, that provides a high current (up to 250mA) even when the input/output voltage differential is small. Low power consumption (3µA) and high accuracy (+/-2%) is achieved through CMOS technology. It allows input voltages as high as 18V with a dropout voltage around 80mV@40mA.

![pic6.jpg](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_pic6.jpg)

# Software
## Firmware Features
- Seek up (short press on CH+) and seek down (long press on CH+) with wrap-around at the band limits.
- Volume 0 - 15 with auto-repeat when the button is held, volume 0 mutes the output.
- The tuner works in mono mode, as the radio has only one speaker. This also reduces the noise of weak stations.
- New user interface on the 128x64 OLED, similar to the [CH32V003 FM Radio Receiver](https://github.com/wagiminator/CH32V003-FM-Receiver):
  - RDS station name in a smoothed 10x16 font in the yellow area at the top, "FM Radio" if no name is received
  - frequency in large 13x32 7-segment digits, updated live during seeking
  - seek indicator ("Seek >>" / "<< Seek") instead of the station name while seeking
  - antenna symbol with signal strength bar, "MHz", volume bar and battery symbol
- Frequency and volume are saved to the EEPROM three seconds after the last change (only if they have changed) and restored at the next power-on.
- Battery monitoring: warning symbol when the battery is getting weak. If the battery is empty, the display and the tuner are switched off.
- Low power consumption of the microcontroller: it runs at 2MHz and spends most of the time in power-down sleep mode.

![PocketRadio_screens.png](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_screens.png)

## Structure
The firmware is located in the folder [software/pocketradio](https://github.com/wagiminator/ATtiny412-PocketRadio/tree/main/software/pocketradio). It is based on the [MCU Templates](https://github.com/wagiminator/MCU-Templates) for the tinyAVR 0/1-series.

|File|Content|
|:-|:-|
|config.h|User configuration (pins, defaults, display, buttons, battery thresholds)|
|makefile|Makefile for compiling, uploading and setting fuses (AVR-GCC, tinyupdi)|
|platformio.ini|PlatformIO project configuration|
|pocketradio.ino|Wrapper file for the Arduino IDE (contains no code)|
|src/main.c|Main program: user interface, buttons, battery, settings, sleep|
|src/system.h|System functions (clock, RTC/PIT, sleep, EEPROM, ...) from the MCU Templates|
|src/gpio.h|GPIO and ADC functions from the MCU Templates|
|src/i2c.c/.h|Hardware I2C (TWI) master functions|
|src/ssd1306_txt.c/.h|SSD1306 OLED text and bitmap functions without screen buffer|
|src/rda5807.c/.h|RDA5807 FM tuner functions with RDS station name (v1.2 adds seek down and mute)|
|avr/|Device support files for ATtiny402/412 (for older AVR-GCC versions)|
|bin/|Pre-compiled firmware (pocketradio.hex and pocketradio.bin)|

## How the Firmware Works
**The tuner.** The FM tuner IC RDA5807MP is controlled via I²C by the ATtiny. It has six writable 16-bit registers (addresses 0x02 - 0x07) and six readable 16-bit registers (addresses 0x0A - 0x0F). The RDA5807 has two methods of write access, a sequential one in which the registers are always written starting from address 0x02 and an indexed method in which the register address is transferred first and then the content. Both methods are determined by different I²C addresses. To transfer the 16-bit register content, the high byte is sent first. The RDA5807 is controlled by setting or clearing certain bits in the respective registers. The details of the meanings of the individual registers can be found in the data sheet. The current register contents are saved in the RDA_regs arrays. The RDA implementation is based on the work of [Maarten Janssen](https://hackaday.io/project/9009-arduino-radio-with-rds). Seeking is done by the tuner itself: the firmware only sets the seek bit and the direction and then reads the current channel and the seek complete flag (STC). The RDS station name (group 0A, block D) is assembled two characters at a time; a character is only taken over when it has been received twice in a row. The mono bit is set during initialization, since the board mixes both audio channels for its single speaker anyway.

**Sleep and time base.** The ATtiny runs at 2MHz (16MHz oscillator with prescaler 8) and spends most of its time in power-down sleep mode. The periodic interrupt timer (PIT) of the RTC, clocked by the internal 32kHz ultra low-power oscillator (1024Hz output), wakes it up every 32 cycles, i.e. every 31.25ms. The interrupt service routine is only a few instructions long, it just clears the interrupt flag. After waking up, the main loop reads the tuner status and the RDS data, checks the buttons, updates the display if something has changed and goes back to sleep. All times (long press, auto-repeat, saving delay, battery check) are counted in these 31.25ms ticks. Sampling the buttons only every 31.25ms also debounces them. During normal reception the microcontroller is awake about 5% of the time (measured in a simulation of the firmware). A higher clock frequency would shorten the awake time, but increase the current while awake by about the same factor; most of the awake time is spent on I²C transfers.

**The display.** The ATtiny402/412 only has 256 bytes of RAM, which is not enough for a screen buffer of the 128x64 OLED (1024 bytes). Therefore the [ssd1306_txt](https://github.com/wagiminator/MCU-Templates/tree/main/Libraries/gcc) library writes text and bitmaps directly into the display RAM at page-aligned positions (8-pixel lines). The screen is divided into page-aligned areas: station name and battery symbol on pages 0-1 (the yellow area of two-color OLEDs), frequency, signal strength and "MHz" on pages 2-5 and the volume bar on page 7. The main loop remembers what is shown and only redraws an element when its content has changed, so there is no flickering and little I²C traffic. The signal strength is updated at most every 250ms. The 13x32 7-segment digits have the same shape as the segment font of the OLED library, but they are assembled at runtime from a segment table (which segments of a digit are on) and a few column patterns, which needs about 300 bytes less flash than the font. The station name uses the smoothed double-size font of the library (David Johnson-Davies' Smooth Big Text algorithm). The bar graphs are generated column by column. The I²C bus runs with the hardware TWI at about 160kHz at 2MHz system clock.

**Buttons.** CH+ starts a seek up when it is released before 600ms, or a seek down when it is held for 600ms. VOL+ and VOL- change the volume immediately; when held, the volume changes every 125ms after about 0.4s. Volume 0 mutes the output via the DMUTE bit of the tuner.

**Settings.** Channel (10 bits) and volume (4 bits) are stored together in one word in the EEPROM. Since the EEPROM of the tinyAVR is mapped into the data space, it is read directly. It is written via the page buffer and the NVM controller command "erase and write page", but only three seconds after the last change and only if the values differ from the stored ones. An erased EEPROM (0xFFFF) is recognized as invalid, then the defaults from config.h are used. The EEPROM data of firmware v1.0 is not taken over.

**Battery.** The ADC measures the internal 1.5V reference against the supply voltage once per second. Since the ATtiny is supplied by the 3.3V regulator, the measured voltage only drops when the battery voltage comes close to the regulator output (dropout). Below 3.2V the battery symbol turns into a warning symbol (with 50mV hysteresis). If the supply voltage stays below 3.0V for about three seconds, the battery is empty: the firmware switches off the display, puts the tuner into power-down mode and sends the microcontroller into permanent sleep. The radio then has to be switched off and the battery recharged. Apart from this case, the display always stays on.

**Flash memory.** The firmware uses 4007 of the 4096 bytes of flash. To make it fit, the digits are generated instead of stored, the EEPROM is accessed directly instead of via the avr-libc functions and the screen layout is kept page-aligned.

## Configuration
The settings can be changed in [config.h](https://github.com/wagiminator/ATtiny412-PocketRadio/blob/main/software/pocketradio/config.h). The system clock is set with `F_CPU` in the makefile (or with the clock setting in the Arduino IDE/PlatformIO).

|Setting|Default|Description|
|:-|:-|:-|
|PIN_VOL_UP|PA3|VOL+ button (active low)|
|PIN_CH_UP|PA6|CH+ button (active low)|
|PIN_VOL_DOWN|PA7|VOL- button (active low)|
|DEFAULT_FREQ|1026|Start frequency in 100kHz (102.6MHz) if the EEPROM holds no settings|
|RDA_INIT_VOL|5|Start volume (0..15) if the EEPROM holds no settings|
|OLED_BRIGHTNESS|96|OLED contrast (0..255)|
|UI_NAME|"FM Radio"|Text shown when no RDS name is received (exactly 8 characters)|
|KEY_LONG|600|CH+ held this long (ms) starts a seek down|
|KEY_DELAY|400|VOL+/- held this long (ms) starts the auto-repeat|
|KEY_REPEAT|150|Auto-repeat interval (ms), resolution 31.25ms|
|BAT_WEAK_MV|3200|Supply voltage (mV) below which the battery warning is shown|
|BAT_EMPTY_MV|3000|Supply voltage (mV) below which display and tuner are switched off|
|SAVE_DELAY|3000|Delay (ms) after the last change before the settings are saved|

## Installing the Firmware
### Pre-compiled Firmware and Fuses
The folder *software/pocketradio/bin* contains the pre-compiled firmware. The same file works for the ATtiny412 and the ATtiny402.

|File|Description|
|:-|:-|
|[pocketradio.hex](https://github.com/wagiminator/ATtiny412-PocketRadio/raw/main/software/pocketradio/bin/pocketradio.hex)|Firmware as Intel HEX file|
|[pocketradio.bin](https://github.com/wagiminator/ATtiny412-PocketRadio/raw/main/software/pocketradio/bin/pocketradio.bin)|Firmware as binary file|

The firmware expects the 16MHz internal oscillator (fuse 2, OSCCFG = 0x01), the system clock of 2MHz is set by the firmware via the prescaler. This is the same fuse setting as for firmware v1.0, so an update does not require new fuses. All fuses: 0:0x00 1:0x00 2:0x01 4:0x00 5:0xC5 6:0x04 7:0x00 8:0x00. Fuse 5 (SYSCFG0 = 0xC5) keeps the UPDI pin enabled and preserves the EEPROM during chip erase. The brown-out detector is disabled (fuse 1), the battery is monitored by the firmware.

Connect the programmer to the UPDI header of the board and set it to 3.3V! The radio should be switched off (or the battery disconnected) and the programmer supplies the board. Suitable programmers are the [SerialUPDI Programmer](https://github.com/wagiminator/AVR-Programmer/tree/master/SerialUPDI_Programmer) or any USB-to-serial converter with a 1k resistor between TXD and RXD (RXD to UPDI), see [AVR-Programmer](https://github.com/wagiminator/AVR-Programmer).

### Web App
Use the [AVR Serial UPDI Programmer web app](https://wagiminator.github.io/apps/serialupdi/) in Chrome, Edge or Opera on a desktop computer to upload *pocketradio.hex* or *pocketradio.bin*. The web app can also set the clock (oscillator fuse, 16MHz) and the fuses.

### tinyupdi
Install the platform-independent command-line tool [tinyupdi](https://pypi.org/project/tinyupdi/) from the [MCU-Flash-Tools](https://github.com/wagiminator/MCU-Flash-Tools) with `pip install tinyupdi`. The `-t` option sets the oscillator fuse for the given clock frequency:
```
tinyupdi -d attiny412 -t 2000000 -f bin/pocketradio.bin
```

### avrdude
```
avrdude -c serialupdi -p t412 -P /dev/ttyUSB0 -U fuse2:w:0x01:m -U fuse5:w:0xC5:m -U flash:w:bin/pocketradio.hex:i
```

### Makefile (Linux/Mac)
Install the toolchain (GCC compiler, Python3 and tinyupdi):
```
sudo apt install build-essential gcc-avr avr-libc
sudo apt install python3 python3-pip
pip install tinyupdi
```
Open a terminal in the folder *software/pocketradio* and run `make flash` to compile and upload the firmware (and set the oscillator fuse). `make fuses` writes all fuses. For the ATtiny402 use `make flash DEVICE=attiny402`.

### Arduino IDE
- Install [megaTinyCore](https://github.com/SpenceKonde/megaTinyCore).
- Open *software/pocketradio/pocketradio.ino*.
- Go to **Tools -> Board -> megaTinyCore** and select **ATtiny412/402/212/202**.
- Choose **Chip:** ATtiny412 or 402, **Clock:** 2 MHz internal, leave the rest at the default settings.
- Go to **Tools -> Programmer** and select **SerialUPDI - 230400 baud**, select the port.
- Go to **Tools -> Burn Bootloader** to burn the fuses, then click **Upload**.

### PlatformIO
Open the folder *software/pocketradio* with the *platformio.ini* in PlatformIO and click **Upload**.

# Building Instructions
Solder all components to the PCB. Place the 40mm speaker in the corresponding cutout on the board. Glue the speaker in place with hot glue. Make sure that the glue is airtight all around to achieve good sound quality. Solder the connection cables between speaker and board. Solder the wire antenna to the corresponding pad on the board. A 75cm (30" = λ / 4) long 28AWG flexible silicone insulated wire works very well.

![pic7.jpg](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_pic7.jpg)

3D print the case. Cases with different heights are available in the "3dprint" folder. Choose the case that matches the height of your battery and speaker. Glue the battery into the case with double-sided tape. Thread the wire antenna through the small hole in the housing. To improve the sound quality, you can pack a foam mat between the battery and the PCB inside the case. This should fit snugly against the outer walls of the housing.

![pic8.jpg](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_pic8.jpg)

Connect the battery to the JST connector on the board. Pay attention to the correct polarity, unfortunately there is no standard here! At the latest now you should upload the firmware (see above). Use the UPDI pads on the board for this. Place the board on the case and screw it with four M2x5mm self-tapping screws.

![pic4.jpg](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_pic4.jpg)

There are different loudspeakers with 40mm diameter. The flatter ones allow the radio to be built more compactly, while the taller ones have better sound quality.

![pic9.jpg](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_pic9.jpg)
![pic10.jpg](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_pic10.jpg)

The size of the battery also affects the size of the radio. In operation, the radio consumes around 100mA - 125mA at 3.7V and medium volume. So a battery with a capacity of 1200mAh should provide around 10 hours of playtime.

![pic11.jpg](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_pic11.jpg)

# Operating Instructions
1. Make sure that the wire antenna is laid as straight as possible horizontally or vertically.
2. Turn on the radio using the power switch.
3. The radio tunes to the last station and volume used (the first time to 102.6MHz).
4. Press "CH+" briefly to search for the next station upwards. Hold "CH+" for more than 0.6 seconds to search downwards. During the search "Seek >>" or "<< Seek" is shown and the frequency runs.
5. Use "VOL+" and "VOL-" to set the volume from 0 to 15, hold the button to change it continuously. At volume 0 the output is muted and the volume bar is empty.
6. The station name is shown as soon as it has been received via RDS (this usually takes one to two seconds). Without RDS, "FM Radio" is shown.
7. When the battery symbol in the upper right corner turns into an empty battery, you should soon recharge the battery via the USB-C port. If the battery is empty, the display goes off. Switch off the radio and recharge the battery.

![pic1.jpg](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_pic1.jpg)

# References, Links and Notes
1. [ATtiny412 Datasheet](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU08/ProductDocuments/DataSheets/ATtiny212-214-412-414-416-DataSheet-DS40002287A.pdf)
2. [RDA5807MP Datasheet](https://datasheet.lcsc.com/lcsc/1806121226_RDA-Microelectronics-RDA5807MP_C167245.pdf)
3. [TC8871 Datasheet](https://datasheet.lcsc.com/lcsc/2202252130_Shenzhen-Fuman-Elec-TC8871_C89482.pdf)
4. [MCP73831 Datasheet](https://datasheet.lcsc.com/lcsc/1809191822_Microchip-Tech-MCP73831T-2ATI-OT_C14879.pdf)
5. [ME6209 Datasheet](https://datasheet.lcsc.com/lcsc/1811081822_MICRONE-Nanjing-Micro-One-Elec-ME6209A33M3G_C83508.pdf)
6. [SSD1306 Datasheet](https://cdn-shop.adafruit.com/datasheets/SSD1306.pdf)
7. [CH32V003 FM Radio Receiver](https://github.com/wagiminator/CH32V003-FM-Receiver) (user interface of this firmware)
8. [MCU Templates](https://github.com/wagiminator/MCU-Templates) (system, GPIO, I2C, OLED and RDA5807 libraries)
9. [Maarten Janssen: Arduino Radio with RDS](https://hackaday.io/project/9009-arduino-radio-with-rds)
10. [David Johnson-Davies: Smooth Big Text](http://www.technoblogy.com/show?3AJ7)
11. [tinyupdi](https://pypi.org/project/tinyupdi/) and [AVR Serial UPDI Programmer Web App](https://wagiminator.github.io/apps/serialupdi/)
12. [ATtiny13A TinyPocketRadio](https://github.com/wagiminator/ATtiny13-TinyPocketRadio)
13. [ATtiny85 TinyFMRadio](https://github.com/wagiminator/ATtiny85-TinyFMRadio)
14. [128x64 OLED on Aliexpress](http://aliexpress.com/wholesale?SearchText=128+64+0.96+oled+new+4pin)

![pic3.jpg](https://raw.githubusercontent.com/wagiminator/ATtiny412-PocketRadio/main/documentation/PocketRadio_pic3.jpg)

# License
![license.png](https://i.creativecommons.org/l/by-sa/3.0/88x31.png)

This work is licensed under Creative Commons Attribution-ShareAlike 3.0 Unported License. 
(http://creativecommons.org/licenses/by-sa/3.0/)
