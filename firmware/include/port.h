// #######################################################################
// ###                                                                 ###
// ###              Port Expanders (2x MCP23S17 over SPI)              ###
// ###                                                                 ###
// #######################################################################
// Device 0 drives the address bus A0-A15 (GPA = A0-A7, GPB = A8-A15).
// Device 1 carries the Z80 control lines, the duo LED D1 and JP5.
//
// Pin numbers are 0..15 per device: 0..7 = GPA0..7, 8..15 = GPB0..7.
// Direction, latch and pull-up are cached, so a pin change is one write
// and never a read-modify-write over SPI.
#ifndef PORT_H
#define PORT_H 1

#include <stdint.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === Devices ===
#define PORT_DEV_COUNT          2			// Number of expanders
#define PORT_DEV_ADDR           0			// Device 0: address bus
#define PORT_DEV_CTRL           1			// Device 1: Z80 control, LEDs, JP5

// === Results of port_init() ===
#define PORT_OK                 0			// both expanders found, Z80 in reset
#define PORT_ERR_DEV0           1			// expander 0 not responding (Z80 still held in reset)
#define PORT_ERR_DEV1           2			// expander 1 not responding (Z80 NOT held, no LED)
#define PORT_ERR_HALT           3			// /HALT low while the Z80 is in reset

// === Pins of device 1 ===
#define PORT_PIN_XRESET         0			// GPA0: /RESET of the Z80 (out)
#define PORT_PIN_HALT           1			// GPA1: /HALT of the Z80 (in)
#define PORT_PIN_LED2           2			// GPA2: LED2 of the duo LED D1, green
#define PORT_PIN_LED1           3			// GPA3: LED1 of the duo LED D1, red
#define PORT_PIN_LED_ERROR      PORT_PIN_LED1	// red (seen on the bench 2026-12-25)
#define PORT_PIN_LED_ACTIVITY   PORT_PIN_LED2	// green (seen on the bench 2026-12-25)

// === Masks of device 1 ===
#define PORT_JP5_MASK           0xFF00		// GPB0-7: JP5, inputs with pull-up

// === JP5 pins in the GPB byte (port_jp5_*) ===
#define PORT_GPB_SHIFT          8			// GPB byte in the 16-bit register pair
#define PORT_JP5_TXD            0x01		// GPB0 = JP5.2: soft serial out
#define PORT_JP5_RXD            0x02		// GPB1 = JP5.3: soft serial in

/************************************************************************/
/* Public                                                               */
/************************************************************************/

/**
 * Inits SPI and both expanders, puts the Z80 into RESET and checks /HALT.
 *
 * All pins of both expanders become inputs before anything else, because
 * a watchdog reset does not reset the expanders. Each device is checked on
 * its own: as long as device 1 answers, the Z80 is held in RESET and the
 * LEDs work, even when device 0 is dead. PB0 (WAIT reset) becomes an
 * output, idle high.
 *
 * @return PORT_OK or PORT_ERR_* (device 0 is reported before device 1).
 */
uint8_t port_init();

/**
 * Sets the direction of one pin.
 *
 * @param dev (I) Device (PORT_DEV_*).
 * @param pin (I) Pin 0..15.
 * @param out (I) 1 = output, 0 = input.
 */
void port_dir(uint8_t dev, uint8_t pin, uint8_t out);

/**
 * Sets the output latch of one pin.
 *
 * @param dev (I) Device (PORT_DEV_*).
 * @param pin (I) Pin 0..15.
 * @param level (I) 1 = high, 0 = low.
 */
void port_set(uint8_t dev, uint8_t pin, uint8_t level);

/**
 * Reads the level of one pin.
 *
 * @param dev (I) Device (PORT_DEV_*).
 * @param pin (I) Pin 0..15.
 * @return 1 = high, 0 = low.
 */
uint8_t port_get(uint8_t dev, uint8_t pin);

/**
 * Switches the pull-up of one pin.
 *
 * @param dev (I) Device (PORT_DEV_*).
 * @param pin (I) Pin 0..15.
 * @param on (I) 1 = pull-up on.
 */
void port_pullup(uint8_t dev, uint8_t pin, uint8_t on);

/**
 * Sets the direction of the whole address bus (device 0).
 *
 * @param out (I) 1 = driven by the controller, 0 = released.
 */
void port_addr_dir(uint8_t out);

/**
 * Puts an address on the bus: one 4-byte SPI write to OLATA/OLATB.
 *
 * @param addr (I) Address A0-A15.
 */
void port_addr_set(uint16_t addr);

/**
 * Reads A0-A7 as the Z80 drives them (the port number of an I/O request).
 *
 * The address bus must be released (port_addr_dir(0)).
 *
 * @return A0-A7.
 */
uint8_t port_addr_get_lo();

/**
 * Reads the JP5 pins (GPB0-7) in one 8-bit access (soft serial sample path).
 *
 * @return GPIOB.
 */
uint8_t port_jp5_read();

/**
 * Writes the JP5 output latch (GPB0-7) in one 8-bit access.
 *
 * @param olat (I) OLATB.
 */
void port_jp5_write(uint8_t olat);

/**
 * Sets the JP5 directions (GPB0-7) in one 8-bit access.
 *
 * @param iodir (I) IODIRB, 1 = input.
 */
void port_jp5_dir(uint8_t iodir);

/**
 * Holds or releases the Z80 /RESET.
 *
 * @param active (I) 1 = /RESET low (Z80 in reset), 0 = released.
 */
void port_z80_reset(uint8_t active);

/**
 * Reads the Z80 /HALT.
 *
 * @return 1 = /HALT low (halted), 0 = high.
 */
uint8_t port_z80_halt();

/**
 * Switches the red LED (errors, high priority).
 *
 * @param on (I) 1 = on.
 */
void port_led_error(uint8_t on);

/**
 * Switches the activity LED (disk access, RAM test).
 *
 * @param on (I) 1 = on.
 */
void port_led_activity(uint8_t on);

#endif
