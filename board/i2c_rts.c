/*
  i2c_rts.c - small blocking I2C1 master for the RTS boards (STM32F401, PB6 SCL / PB7 SDA).

  Part of RTS-CE. Copyright (c) 2026 RealTime CNC. GPLv3-or-later; see COPYING.

  Provides the I2C functions grblHAL's plugin API expects (grbl/plugins.h: i2c_start, i2c_probe,
  i2c_send, i2c_receive, i2c_transfer) in place of the STM32F4xx driver's i2c.c, which is built on
  the ST HAL I2C module with interrupts and DMA. On the RTS boards the bus only carries the
  settings EEPROM and the TCA9555 expander, and every transfer is made from the foreground, so a
  polled driver is enough, uses far less flash, and returns only when a transfer has finished.

  Register sequences follow the STM32F401 reference manual (RM0368), I2C master mode:
  transmitter, and receiver for 1, 2 and more than 2 bytes. Every wait has a timeout; on any
  error the transfer is ended with STOP and the peripheral is reset, so a stuck bus recovers.
*/

#include "driver.h"

#if I2C_ENABLE

#include "grbl/plugins.h"
#include "grbl/hal.h"

#define I2C_SPEED_HZ        400000UL
#define I2C_TIMEOUT_US      25000UL

#define SCL_PIN             6
#define SDA_PIN             7

static bool started = false;

//
// Low level
//

static inline uint32_t cycles_per_us (void)
{
    return SystemCoreClock / 1000000UL;
}

// Waits until (SR1 & mask) is set. Fails on timeout or on a NACK (AF).
static bool wait_sr1 (uint32_t mask)
{
    uint32_t start = DWT->CYCCNT, limit = I2C_TIMEOUT_US * cycles_per_us();

    while(!(I2C1->SR1 & mask)) {
        if(I2C1->SR1 & (I2C_SR1_AF|I2C_SR1_BERR|I2C_SR1_ARLO))
            return false;
        if(DWT->CYCCNT - start > limit)
            return false;
    }

    return true;
}

static bool wait_not_busy (void)
{
    uint32_t start = DWT->CYCCNT, limit = I2C_TIMEOUT_US * cycles_per_us();

    while(I2C1->SR2 & I2C_SR2_BUSY) {
        if(DWT->CYCCNT - start > limit)
            return false;
    }

    return true;
}

static void pins_af (void)
{
    GPIO_InitTypeDef gpio = {
        .Pin = (1 << SCL_PIN)|(1 << SDA_PIN),
        .Mode = GPIO_MODE_AF_OD,
        .Pull = GPIO_PULLUP,
        .Speed = GPIO_SPEED_FREQ_VERY_HIGH,
        .Alternate = GPIO_AF4_I2C1
    };

    HAL_GPIO_Init(GPIOB, &gpio);
}

// If a device was left holding SDA low (reset mid-transfer), clock SCL until it lets go.
static void bus_recover (void)
{
    GPIO_InitTypeDef gpio = {
        .Pin = (1 << SCL_PIN)|(1 << SDA_PIN),
        .Mode = GPIO_MODE_OUTPUT_OD,
        .Pull = GPIO_PULLUP,
        .Speed = GPIO_SPEED_FREQ_VERY_HIGH
    };

    GPIOB->BSRR = (1 << SCL_PIN)|(1 << SDA_PIN);
    HAL_GPIO_Init(GPIOB, &gpio);

    for(uint_fast8_t i = 0; i < 9 && !(GPIOB->IDR & (1 << SDA_PIN)); i++) {
        GPIOB->BSRR = (uint32_t)(1 << SCL_PIN) << 16;
        for(volatile uint32_t d = 0; d < 100; d++);
        GPIOB->BSRR = (1 << SCL_PIN);
        for(volatile uint32_t d = 0; d < 100; d++);
    }

    // STOP condition: SDA low -> high while SCL is high.
    GPIOB->BSRR = (uint32_t)(1 << SDA_PIN) << 16;
    for(volatile uint32_t d = 0; d < 100; d++);
    GPIOB->BSRR = (1 << SDA_PIN);
}

static void peripheral_init (void)
{
    uint32_t pclk1 = HAL_RCC_GetPCLK1Freq(), mhz = pclk1 / 1000000UL;

    __HAL_RCC_I2C1_FORCE_RESET();
    __HAL_RCC_I2C1_RELEASE_RESET();

    I2C1->CR1 = I2C_CR1_SWRST;
    I2C1->CR1 = 0;
    I2C1->CR2 = mhz;                                            // peripheral clock, MHz
    I2C1->CCR = I2C_CCR_FS | (pclk1 / (3 * I2C_SPEED_HZ));      // fast mode, duty 2:1
    I2C1->TRISE = (mhz * 300) / 1000 + 1;                       // 300 ns max rise time
    I2C1->CR1 = I2C_CR1_PE;
}

static void bus_reset (void)
{
    I2C1->CR1 = 0;
    bus_recover();
    pins_af();
    peripheral_init();
}

// Bus free for a new transfer. A bus still busy after the timeout is reset once.
static bool bus_ready (void)
{
    if(!started)
        return false;

    if(wait_not_busy())
        return true;

    bus_reset();

    return wait_not_busy();
}

// Ends a failed transfer and leaves the bus ready for the next one.
static bool fail (void)
{
    I2C1->CR1 |= I2C_CR1_STOP;
    I2C1->SR1 = 0;  // clear AF, BERR, ARLO
    if(!wait_not_busy())
        bus_reset();
    I2C1->CR1 &= ~(I2C_CR1_ACK|I2C_CR1_POS);

    return false;
}

static inline void clear_addr (void)
{
    (void)I2C1->SR1;
    (void)I2C1->SR2;
}

// START (or repeated START) and address. dir: 0 = write, 1 = read. Leaves ADDR set (not cleared).
static bool start_addr (i2c_address_t address, uint8_t dir)
{
    I2C1->CR1 |= I2C_CR1_START;

    if(!wait_sr1(I2C_SR1_SB))
        return false;

    I2C1->DR = (uint8_t)((address << 1) | dir);

    return wait_sr1(I2C_SR1_ADDR);
}

static bool write_bytes (const uint8_t *data, size_t size)
{
    if(size == 0)
        return true;    // BTF is never set without data

    while(size--) {
        if(!wait_sr1(I2C_SR1_TXE))
            return false;
        I2C1->DR = *data++;
    }

    return wait_sr1(I2C_SR1_BTF);
}

// Reads size bytes after a START + read address (ADDR still set). Ends with STOP.
static bool read_bytes (uint8_t *data, size_t size)
{
    if(size == 1) {
        I2C1->CR1 &= ~I2C_CR1_ACK;
        __disable_irq();
        clear_addr();
        I2C1->CR1 |= I2C_CR1_STOP;
        __enable_irq();
        if(!wait_sr1(I2C_SR1_RXNE))
            return false;
        *data = (uint8_t)I2C1->DR;

    } else if(size == 2) {
        // ACK low with POS high: the first byte is ACKed, the second (next in the shift
        // register) NACKed.
        I2C1->CR1 = (I2C1->CR1 & ~I2C_CR1_ACK) | I2C_CR1_POS;
        clear_addr();
        if(!wait_sr1(I2C_SR1_BTF))
            return false;
        __disable_irq();
        I2C1->CR1 |= I2C_CR1_STOP;
        data[0] = (uint8_t)I2C1->DR;
        __enable_irq();
        data[1] = (uint8_t)I2C1->DR;
        I2C1->CR1 &= ~I2C_CR1_POS;

    } else {
        I2C1->CR1 |= I2C_CR1_ACK;
        clear_addr();
        while(size > 3) {
            if(!wait_sr1(I2C_SR1_RXNE))
                return false;
            *data++ = (uint8_t)I2C1->DR;
            size--;
        }
        // Last three bytes: wait until N-2 is in DR and N-1 in the shift register, NACK the last
        // byte, read N-2, wait until N-1 is in DR and N in the shift register, then STOP.
        if(!wait_sr1(I2C_SR1_BTF))
            return false;
        I2C1->CR1 &= ~I2C_CR1_ACK;
        *data++ = (uint8_t)I2C1->DR;
        if(!wait_sr1(I2C_SR1_BTF))
            return false;
        __disable_irq();
        I2C1->CR1 |= I2C_CR1_STOP;
        *data++ = (uint8_t)I2C1->DR;
        __enable_irq();
        if(!wait_sr1(I2C_SR1_RXNE))
            return false;
        *data = (uint8_t)I2C1->DR;
    }

    return wait_not_busy();
}

//
// grblHAL plugin API
//

i2c_cap_t i2c_start (void)
{
    static i2c_cap_t cap = {0};

    if(started)
        return cap;

    // The timeouts use the DWT cycle counter. main.c starts it only if trace is off, so make
    // sure it runs (a debugger can leave TRCENA set with the counter stopped).
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

    __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_I2C1_CLK_ENABLE();

    bus_recover();
    pins_af();
    peripheral_init();

    static const periph_pin_t scl = {
        .function = Output_SCK,
        .group = PinGroup_I2C,
        .port = GPIOB,
        .pin = SCL_PIN,
        .mode = { .mask = PINMODE_OD }
    };

    static const periph_pin_t sda = {
        .function = Bidirectional_SDA,
        .group = PinGroup_I2C,
        .port = GPIOB,
        .pin = SDA_PIN,
        .mode = { .mask = PINMODE_OD }
    };

    hal.periph_port.register_pin(&scl);
    hal.periph_port.register_pin(&sda);

    cap.started = On;
    started = true;

    return cap;
}

bool i2c_probe (i2c_address_t address)
{
    if(!bus_ready())
        return false;

    if(!start_addr(address, 0))
        return fail();

    clear_addr();
    I2C1->CR1 |= I2C_CR1_STOP;

    return wait_not_busy();
}

bool i2c_send (i2c_address_t address, uint8_t *data, size_t size, bool block)
{
    (void)block;    // always blocking

    if(!bus_ready())
        return false;

    if(!start_addr(address, 0))
        return fail();

    clear_addr();

    if(!write_bytes(data, size))
        return fail();

    I2C1->CR1 |= I2C_CR1_STOP;

    return wait_not_busy();
}

bool i2c_receive (i2c_address_t address, uint8_t *data, size_t size, bool block)
{
    (void)block;    // always blocking

    if(size == 0 || !bus_ready())
        return false;

    if(!start_addr(address, 1) || !read_bytes(data, size))
        return fail();

    return true;
}

// Register (memory) access: 1- or 2-byte register address, MSB first, then data.
bool i2c_transfer (i2c_transfer_t *i2c, bool read)
{
    uint8_t reg[2];
    size_t reg_bytes = i2c->word_addr_bytes == 2 ? 2 : 1;

    if(reg_bytes == 2) {
        reg[0] = (uint8_t)(i2c->word_addr >> 8);
        reg[1] = (uint8_t)i2c->word_addr;
    } else
        reg[0] = (uint8_t)i2c->word_addr;

    if(!bus_ready())
        return false;

    if(!start_addr(i2c->address, 0))
        return fail();

    clear_addr();

    if(!write_bytes(reg, reg_bytes))
        return fail();

    if(read) {
        if(i2c->count == 0)
            return fail();
        if(!start_addr(i2c->address, 1) || !read_bytes(i2c->data, i2c->count))   // repeated START
            return fail();
    } else {
        if(i2c->count && !write_bytes(i2c->data, i2c->count))
            return fail();
        I2C1->CR1 |= I2C_CR1_STOP;
        if(!wait_not_busy())
            return fail();
    }

    return true;
}

#endif // I2C_ENABLE
