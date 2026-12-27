// #######################################################################
// ###                                                                 ###
// ###              Port Expanders (2x MCP23S17 over SPI)              ###
// ###                                                                 ###
// #######################################################################
#include "port.h"
#include "pins.h"

#include <avr/io.h>
#include <util/delay.h>

/************************************************************************/
/* Definitions                                                          */
/************************************************************************/
// === MCP23S17 (IOCON.BANK = 0: A/B registers interleaved) ===
#define PORT_MCP_WRITE          0x40		// opcode, address bits 3..1
#define PORT_MCP_READ           0x41
#define PORT_REG_IODIR          0x00		// 1 = input
#define PORT_REG_IPOL           0x02
#define PORT_REG_GPINTEN        0x04
#define PORT_REG_DEFVAL         0x06
#define PORT_REG_INTCON         0x08
#define PORT_REG_IOCON          0x0A
#define PORT_REG_IOCON_BANK1    0x05		// IOCON if BANK=1 was left set (GPINTENB in BANK=0)
#define PORT_REG_GPPU           0x0C
#define PORT_REG_GPIO           0x12
#define PORT_REG_OLAT           0x14
#define PORT_REG_B              1			// register of port B = port A + 1 (BANK 0)
#define PORT_IOCON_HAEN         (1<<3)		// hardware address enable

// === Timing ===
#define PORT_RESET_SETTLE_MS    10			// /RESET low before /HALT is checked

/************************************************************************/
/* SRAM                                                                 */
/************************************************************************/
static uint16_t g_port_olat[PORT_DEV_COUNT];	// output latch (cache)
static uint16_t g_port_iodir[PORT_DEV_COUNT];	// direction, 1 = input (cache)
static uint16_t g_port_gppu[PORT_DEV_COUNT];	// pull-ups (cache)

/************************************************************************/
/* Prototypes                                                           */
/************************************************************************/

/**
 * Shifts one byte over SPI.
 *
 * @param b (I) Byte to send.
 * @return Byte received.
 */
static uint8_t _port_spi_io(uint8_t b);

/**
 * Writes a 16-bit register pair (A, then B) of one expander.
 *
 * @param dev (I) Device.
 * @param reg (I) Register of port A.
 * @param val (I) Low byte to A, high byte to B.
 */
static void _port_write16(uint8_t dev, uint8_t reg, uint16_t val);

/**
 * Writes one 8-bit register of one expander.
 *
 * @param dev (I) Device.
 * @param reg (I) Register.
 * @param val (I) Value.
 */
static void _port_write8(uint8_t dev, uint8_t reg, uint8_t val);

/**
 * Reads a 16-bit register pair (A, then B) of one expander.
 *
 * @param dev (I) Device.
 * @param reg (I) Register of port A.
 * @return Low byte from A, high byte from B.
 */
static uint16_t _port_read16(uint8_t dev, uint8_t reg);

/**
 * Reads one 8-bit register of one expander.
 *
 * @param dev (I) Device.
 * @param reg (I) Register.
 * @return Register value.
 */
static uint8_t _port_read8(uint8_t dev, uint8_t reg);

/**
 * Sets or clears one bit of a cached register and writes it out.
 *
 * @param cache (IO) The cached register pair.
 * @param dev (I) Device.
 * @param reg (I) Register of port A.
 * @param pin (I) Pin 0..15.
 * @param on (I) 1 = set the bit.
 */
static void _port_bit(uint16_t* cache, uint8_t dev, uint8_t reg, uint8_t pin, uint8_t on);

/************************************************************************/
/* Public                                                               */
/************************************************************************/

// Inits SPI and both expanders.
uint8_t port_init() {
    // SPI pins: both selects high before they become outputs
    PORTB|=(PINB_CS_PORT|PINB_CS_SD);
    DDRB|=(PINB_CS_PORT|PINB_CS_SD|PINB_MOSI|PINB_SCK);
    DDRB&=~(PINB_MISO);
    PORTB|=(PINB_MISO);						// pull-up: a missing expander reads 0xFF
    SPCR=(1<<SPE)|(1<<MSTR);				// master, mode 0
    SPSR=(1<<SPI2X);						// F_CPU/2 = 10 MHz

    // WAIT reset is an output from the start, idle high
    PORTB|=(PINB_WAIT);
    DDRB|=(PINB_WAIT);

    // a foreign firmware may have left IOCON.BANK=1: there IOCON sits at
    // 0x05, which in BANK=0 is GPINTENB - writing 0 is harmless either way
    for (uint8_t dev=0;dev<PORT_DEV_COUNT;dev++) {
        _port_write16(dev,PORT_REG_IOCON_BANK1,0);
    }
    // let go of everything first; with HAEN still off every chip hears
    // every address, so this reaches both in any state
    for (uint8_t dev=0;dev<PORT_DEV_COUNT;dev++) {
        _port_write16(dev,PORT_REG_IODIR,0xFFFF);
    }
    // HAEN with the device address in the same write: on a cold start the
    // first write reaches both chips, after a warm start each its own
    for (uint8_t dev=0;dev<PORT_DEV_COUNT;dev++) {
        _port_write16(dev,PORT_REG_IOCON,(PORT_IOCON_HAEN<<8)|PORT_IOCON_HAEN);
    }
    // each device checked and set up on its own: a dead address expander
    // must not leave the Z80 running and the red LED dark
    uint8_t err=PORT_OK;
    for (uint8_t dev=PORT_DEV_COUNT;dev-->0;) {
        if ((uint8_t)_port_read16(dev,PORT_REG_IOCON)!=PORT_IOCON_HAEN) {
            err=(uint8_t)(PORT_ERR_DEV0+dev);
            continue;
        }
        // everything a warm start could have left behind
        _port_write16(dev,PORT_REG_IPOL,0);
        _port_write16(dev,PORT_REG_GPINTEN,0);
        _port_write16(dev,PORT_REG_DEFVAL,0);
        _port_write16(dev,PORT_REG_INTCON,0);
        _port_write16(dev,PORT_REG_OLAT,0);
        _port_write16(dev,PORT_REG_GPPU,0);
        g_port_olat[dev]=0;
        g_port_iodir[dev]=0xFFFF;
        g_port_gppu[dev]=0;
    }
    if (err==PORT_ERR_DEV1) {
        return err;							// no /RESET, no LED reachable
    }

    // Z80 into reset: latch low first, then drive
    port_z80_reset(1);
    port_dir(PORT_DEV_CTRL,PORT_PIN_XRESET,1);
    port_led_error(0);
    port_led_activity(0);
    port_dir(PORT_DEV_CTRL,PORT_PIN_LED_ERROR,1);
    port_dir(PORT_DEV_CTRL,PORT_PIN_LED_ACTIVITY,1);
    g_port_gppu[PORT_DEV_CTRL]|=PORT_JP5_MASK;
    _port_write16(PORT_DEV_CTRL,PORT_REG_GPPU,g_port_gppu[PORT_DEV_CTRL]);

    if (err!=PORT_OK) {
        return err;
    }
    _delay_ms(PORT_RESET_SETTLE_MS);
    if (port_z80_halt()) {
        return PORT_ERR_HALT;
    }
    return PORT_OK;
}

// Sets the direction of one pin.
void port_dir(uint8_t dev, uint8_t pin, uint8_t out) {
    _port_bit(&g_port_iodir[dev],dev,PORT_REG_IODIR,pin,!out);
}

// Sets the output latch of one pin.
void port_set(uint8_t dev, uint8_t pin, uint8_t level) {
    _port_bit(&g_port_olat[dev],dev,PORT_REG_OLAT,pin,level);
}

// Reads the level of one pin.
uint8_t port_get(uint8_t dev, uint8_t pin) {
    return (_port_read16(dev,PORT_REG_GPIO)>>pin)&1;
}

// Switches the pull-up of one pin.
void port_pullup(uint8_t dev, uint8_t pin, uint8_t on) {
    _port_bit(&g_port_gppu[dev],dev,PORT_REG_GPPU,pin,on);
}

// Reads the JP5 pins (GPB0-7) in one 8-bit access (soft serial sample path).
uint8_t port_jp5_read() {
    return _port_read8(PORT_DEV_CTRL,PORT_REG_GPIO+PORT_REG_B);
}

// Writes the JP5 output latch (GPB0-7) in one 8-bit access.
void port_jp5_write(uint8_t olat) {
    g_port_olat[PORT_DEV_CTRL]=(uint16_t)((g_port_olat[PORT_DEV_CTRL]&~PORT_JP5_MASK)|((uint16_t)olat<<PORT_GPB_SHIFT));
    _port_write8(PORT_DEV_CTRL,PORT_REG_OLAT+PORT_REG_B,olat);
}

// Sets the JP5 directions (GPB0-7) in one 8-bit access.
void port_jp5_dir(uint8_t iodir) {
    g_port_iodir[PORT_DEV_CTRL]=(uint16_t)((g_port_iodir[PORT_DEV_CTRL]&~PORT_JP5_MASK)|((uint16_t)iodir<<PORT_GPB_SHIFT));
    _port_write8(PORT_DEV_CTRL,PORT_REG_IODIR+PORT_REG_B,iodir);
}

// Sets the direction of the whole address bus.
void port_addr_dir(uint8_t out) {
    g_port_iodir[PORT_DEV_ADDR]=out?0x0000:0xFFFF;
    _port_write16(PORT_DEV_ADDR,PORT_REG_IODIR,g_port_iodir[PORT_DEV_ADDR]);
}

// Puts an address on the bus.
void port_addr_set(uint16_t addr) {
    g_port_olat[PORT_DEV_ADDR]=addr;
    _port_write16(PORT_DEV_ADDR,PORT_REG_OLAT,addr);
}

// Reads A0-A7 as the Z80 drives them (the port number of an I/O request).
uint8_t port_addr_get_lo() {
    return _port_read8(PORT_DEV_ADDR,PORT_REG_GPIO);
}

// Holds or releases the Z80 /RESET.
void port_z80_reset(uint8_t active) {
    port_set(PORT_DEV_CTRL,PORT_PIN_XRESET,!active);
}

// Reads the Z80 /HALT.
uint8_t port_z80_halt() {
    return !port_get(PORT_DEV_CTRL,PORT_PIN_HALT);
}

// Switches the red LED.
void port_led_error(uint8_t on) {
    port_set(PORT_DEV_CTRL,PORT_PIN_LED_ERROR,on);
}

// Switches the activity LED.
void port_led_activity(uint8_t on) {
    port_set(PORT_DEV_CTRL,PORT_PIN_LED_ACTIVITY,on);
}

/************************************************************************/
/* Private                                                              */
/************************************************************************/

// Shifts one byte over SPI.
static uint8_t _port_spi_io(uint8_t b) {
    SPDR=b;
    while (!(SPSR&(1<<SPIF))) {
    }
    return SPDR;
}

// Writes a 16-bit register pair.
static void _port_write16(uint8_t dev, uint8_t reg, uint16_t val) {
    CS_PORT();
    _port_spi_io((uint8_t)(PORT_MCP_WRITE|(dev<<1)));
    _port_spi_io(reg);
    _port_spi_io((uint8_t)val);
    _port_spi_io((uint8_t)(val>>8));		// sequential mode carries it to B
    CS_NONE();
}

// Writes one 8-bit register of one expander.
static void _port_write8(uint8_t dev, uint8_t reg, uint8_t val) {
    CS_PORT();
    _port_spi_io((uint8_t)(PORT_MCP_WRITE|(dev<<1)));
    _port_spi_io(reg);
    _port_spi_io(val);
    CS_NONE();
}

// Reads a 16-bit register pair.
static uint16_t _port_read16(uint8_t dev, uint8_t reg) {
    CS_PORT();
    _port_spi_io((uint8_t)(PORT_MCP_READ|(dev<<1)));
    _port_spi_io(reg);
    uint8_t lo=_port_spi_io(0);
    uint8_t hi=_port_spi_io(0);
    CS_NONE();
    return (uint16_t)(((uint16_t)hi<<8)|lo);
}

// Reads one 8-bit register of one expander.
static uint8_t _port_read8(uint8_t dev, uint8_t reg) {
    CS_PORT();
    _port_spi_io((uint8_t)(PORT_MCP_READ|(dev<<1)));
    _port_spi_io(reg);
    uint8_t b=_port_spi_io(0);
    CS_NONE();
    return b;
}

// Sets or clears one bit of a cached register and writes it out.
static void _port_bit(uint16_t* cache, uint8_t dev, uint8_t reg, uint8_t pin, uint8_t on) {
    uint16_t mask=(uint16_t)(1u<<pin);
    if (on) {
        *cache|=mask;
    } else {
        *cache&=(uint16_t)~mask;
    }
    _port_write16(dev,reg,*cache);
}
