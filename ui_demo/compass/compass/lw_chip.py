# LCD Wizard: stops the build when platformio.ini's board has another chip than
# the design (ESP32-S3), before the libraries fail on it with errors that do
# not say so. lcd_pins.h checks the same for the Arduino IDE.
Import("env")

WANT = "esp32s3"
NAMES = [("esp32s2", "an ESP32-S2"), ("esp32s3", "an ESP32-S3"), ("esp32c2", "an ESP32-C2"), ("esp32c3", "an ESP32-C3"), ("esp32c5", "an ESP32-C5"), ("esp32c61", "an ESP32-C61"), ("esp32c6", "an ESP32-C6"), ("esp32h2", "an ESP32-H2"), ("esp32p4", "an ESP32-P4"), ("esp32", "an ESP32"), ("rp2040", "an RP2040"), ("rp2350", "an RP2350"), ("stm32f4", "an STM32F4"), ("stm32f7", "an STM32F7"), ("stm32h7", "an STM32H7"), ("stm32", "an STM32")]


def lw_chip():
    mcu = str(env.BoardConfig().get("build.mcu", "")).lower()
    if not mcu or (mcu.startswith(WANT) if WANT.startswith("stm32") else mcu == WANT):
        return
    name = next((n for p, n in NAMES if (mcu.startswith(p) if p.startswith("stm32") else mcu == p)), "a " + mcu)
    print("Wrong board: board = %s in platformio.ini is %s, and this project is for an ESP32-S3. Put board = esp32-s3-devkitc-1 back in platformio.ini, or the name of another board with an ESP32-S3. If %s is the chip your board has, choose your board under Hardware > Board in LCD Wizard and export again." % (env.subst("$BOARD"), name, name))
    env.Exit(1)


lw_chip()
