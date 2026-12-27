
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"





/*
 * ============================================================
 * MODULE 1: REGISTER DEFINITIONS
 * All addresses from ESP32-S3 TRM (Technical Reference Manual)
 * ============================================================
 */

/* --- UART0 registers (TRM Chapter 18, base = 0x60000000) --- */
#define UART0_BASE              0x60000000UL
/* Write a byte here to transmit it. Read to receive. (FIFO = 128 bytes deep) */
#define UART0_FIFO_REG          (*(volatile uint32_t *)(UART0_BASE + 0x000))
/* Status register — tells us how full the TX FIFO is */
#define UART0_STATUS_REG        (*(volatile uint32_t *)(UART0_BASE + 0x01C))
/* Bits 7:0 of STATUS = number of bytes currently waiting in TX FIFO */
#define UART_TXFIFO_CNT_MASK    0xFF
#define UART_TXFIFO_MAX         127   // TX FIFO holds 128 bytes max

/* --- GPIO registers (TRM Chapter 6, base = 0x60004000) --- */
#define GPIO_BASE               0x60004000UL
/* Pins 0-31 */
#define GPIO_OUT_REG            (*(volatile uint32_t *)(GPIO_BASE + 0x004)) // current output state (readback)
#define GPIO_OUT_W1TS_REG       (*(volatile uint32_t *)(GPIO_BASE + 0x008)) // set HIGH
#define GPIO_OUT_W1TC_REG       (*(volatile uint32_t *)(GPIO_BASE + 0x00C)) // set LOW
#define GPIO_ENABLE_W1TS_REG    (*(volatile uint32_t *)(GPIO_BASE + 0x024)) // enable output
#define GPIO_IN_REG             (*(volatile uint32_t *)(GPIO_BASE + 0x03C)) // read input
/* Pins 32-48 (bit index = pin - 32) */
#define GPIO_OUT1_REG           (*(volatile uint32_t *)(GPIO_BASE + 0x010)) // current output state (readback)
#define GPIO_OUT1_W1TS_REG      (*(volatile uint32_t *)(GPIO_BASE + 0x014)) // set HIGH
#define GPIO_OUT1_W1TC_REG      (*(volatile uint32_t *)(GPIO_BASE + 0x018)) // set LOW
#define GPIO_ENABLE1_W1TS_REG   (*(volatile uint32_t *)(GPIO_BASE + 0x030)) // enable output
#define GPIO_IN1_REG            (*(volatile uint32_t *)(GPIO_BASE + 0x040)) // read input

/* GPIO2 is just an arbitrary output pin for the register-readback demo —
 * no LED is wired here, we're proving the write happened in hardware,
 * not watching for light. */
#define OUTPUT_TEST_PIN     2

/* GPIO0 is the onboard BOOT button on every ESP32-S3 dev board — already
 * pulled up in hardware, no wiring needed. Pressed = reads 0 (active LOW). */
#define BOOT_BUTTON_PIN     0


/*
 * ============================================================
 * MODULE 2: UART BARE METAL FUNCTIONS
 * No printf, no esp_log — just raw register writes
 * ============================================================
 */

/* Wait until TX FIFO has space, then write one byte */
static void uart_write_byte(char c)
{
    /* Wait until TX FIFO count < max (i.e. there is space) */
    while (((UART0_STATUS_REG >> 16) & 0xFF) >= UART_TXFIFO_MAX) {
        /* busy wait — FIFO is full, wait for hardware to drain it */
    }
    UART0_FIFO_REG = (uint32_t)c;
}

/* Write a null-terminated string to UART0 */
static void uart_print(const char *str)
{
    while (*str) {
        uart_write_byte(*str++);
    }
}

/* Write a string followed by newline */
static void uart_println(const char *str)
{
    uart_print(str);
    uart_write_byte('\r');
    uart_write_byte('\n');
}

/* Write a 32-bit unsigned integer as decimal */
static void uart_print_uint(uint32_t val)
{
    if (val == 0) {
        uart_write_byte('0');
        return;
    }
    char buf[12];
    int i = 0;
    while (val > 0) {
        buf[i++] = '0' + (val % 10);
        val /= 10;
    }
    /* digits are reversed — print backwards */
    while (i > 0) {
        uart_write_byte(buf[--i]);
    }
}

/* Write a 32-bit value as hex (e.g. 0x60004008) */
static void uart_print_hex(uint32_t val)
{
    const char hex[] = "0123456789ABCDEF";
    uart_print("0x");
    for (int shift = 28; shift >= 0; shift -= 4) {
        uart_write_byte(hex[(val >> shift) & 0xF]);
    }
}


/*
 * ============================================================
 * MODULE 3: GPIO BARE METAL
 * ============================================================
 */

static void gpio_set_output(int pin)
{
    if (pin < 32) {
        GPIO_ENABLE_W1TS_REG = (1UL << pin);        // enable pin as output
    } else {
        GPIO_ENABLE1_W1TS_REG = (1UL << (pin - 32));
    }
}

static void gpio_set_high(int pin)
{
    if (pin < 32) {
        GPIO_OUT_W1TS_REG = (1UL << pin);
    } else {
        GPIO_OUT1_W1TS_REG = (1UL << (pin - 32));
    }
}

static void gpio_set_low(int pin)
{
    if (pin < 32) {
        GPIO_OUT_W1TC_REG = (1UL << pin);
    } else {
        GPIO_OUT1_W1TC_REG = (1UL << (pin - 32));
    }
}

static int gpio_read(int pin)
{
    if (pin < 32) {
        return (GPIO_IN_REG >> pin) & 0x1;
    } else {
        return (GPIO_IN1_REG >> (pin - 32)) & 0x1;
    }
}


/*
 * ============================================================
 * app_main — your program starts here
 * ============================================================
 */
void app_main(void)
{
    gpio_set_output(OUTPUT_TEST_PIN);
    /* BOOT_BUTTON_PIN needs no setup — it's an input by default at reset,
     * and already has a hardware pull-up on every ESP32-S3 dev board. */

    uart_println("==================================");
    uart_println("ESP32-S3 GPIO — register readback + BOOT button input");
    uart_println("==================================");
    uart_println("No LED needed: we prove GPIO2's output register really");
    uart_println("flips, and read the onboard BOOT button (GPIO0) live.");
    uart_println("Press and release the BOOT button any time to see it react.");
    uart_println("----------------------------------");

    int last_button_state = -1; // force a print on the very first read

    while (1)
    {
        /* --- Output half: toggle GPIO2, prove it in the register --- */
        gpio_set_high(OUTPUT_TEST_PIN);
        uart_print("GPIO");
        uart_print_uint(OUTPUT_TEST_PIN);
        uart_print(" -> HIGH | GPIO_OUT_REG readback = ");
        uart_print_hex(GPIO_OUT_REG);
        uart_println("");

        gpio_set_low(OUTPUT_TEST_PIN);
        uart_print("GPIO");
        uart_print_uint(OUTPUT_TEST_PIN);
        uart_print(" -> LOW  | GPIO_OUT_REG readback = ");
        uart_print_hex(GPIO_OUT_REG);
        uart_println("");

        /* --- Input half: read the BOOT button, print only on change --- */
        int button_state = gpio_read(BOOT_BUTTON_PIN);
        if (button_state != last_button_state) {
            uart_println(button_state == 0
                ? ">>> BOOT button PRESSED (GPIO0 = 0)"
                : ">>> BOOT button RELEASED (GPIO0 = 1)");
            last_button_state = button_state;
        }

        vTaskDelay(200 / portTICK_PERIOD_MS);
    }
}
