#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <signal.h>

#define PIO_BASE_ADDR   0x01C20000
#define PIO_OFFSET      0x800
#define MAP_SIZE        4096

#define PB_OFFSET       (1 * 0x24)
#define PC_OFFSET       (2 * 0x24)
#define PH_OFFSET       (7 * 0x24)
#define DATA_OFFSET     0x10

static volatile int keep_running = 1;

void int_handler(int dummy) {
    (void)dummy;
    keep_running = 0;
}

static inline void set_pin_mode(volatile uint32_t *port_base, int pin, uint32_t mode) {
    int reg_idx = pin / 8;
    int bit_shift = (pin % 8) * 4;
    volatile uint32_t *cfg_reg = port_base + reg_idx;
    uint32_t val = *cfg_reg;
    val &= ~(0x7U << bit_shift);
    val |= ((mode & 0x7U) << bit_shift);
    *cfg_reg = val;
}

int main(void) {
    signal(SIGINT, int_handler);

    int fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (fd < 0) {
        perror("Failed to open /dev/mem (run with sudo)");
        return 1;
    }

    void *map_base = mmap(NULL, MAP_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, PIO_BASE_ADDR);
    if (map_base == MAP_FAILED) {
        perror("mmap failed");
        close(fd);
        return 1;
    }

    volatile uint8_t *pio = (volatile uint8_t *)map_base + PIO_OFFSET;
    volatile uint32_t *pb = (volatile uint32_t *)(pio + PB_OFFSET);
    volatile uint32_t *pc = (volatile uint32_t *)(pio + PC_OFFSET);
    volatile uint32_t *ph = (volatile uint32_t *)(pio + PH_OFFSET);

    // CMP (PH5, Pin 3) as INPUT (000)
    set_pin_mode(ph, 5, 0);

    // 4 Control Clocks as OUTPUT (001)
    set_pin_mode(ph, 4, 1);   // MUX_CLK (Pin 5)
    set_pin_mode(pb, 0, 1);   // IO_CLK  (Pin 8)
    set_pin_mode(pb, 1, 1);   // CM_CLK  (Pin 10)
    set_pin_mode(pb, 3, 1);   // I_CTRL  (Pin 12)

    // 8 DAC Bits (S1-S8) as OUTPUT (001)
    set_pin_mode(pc, 4, 1);   // S1 LSB  (Pin 11)
    set_pin_mode(pc, 7, 1);   // S2      (Pin 13)
    set_pin_mode(pc, 17, 1);  // S3      (Pin 15)
    set_pin_mode(pb, 2, 1);   // S4      (Pin 16)
    set_pin_mode(pc, 0, 1);   // S5      (Pin 19)
    set_pin_mode(pc, 1, 1);   // S6      (Pin 21)
    set_pin_mode(pc, 2, 1);   // S7      (Pin 23)
    set_pin_mode(pc, 3, 1);   // S8 MSB  (Pin 24)

    volatile uint32_t *pb_data = pb + (DATA_OFFSET / 4);
    volatile uint32_t *pc_data = pc + (DATA_OFFSET / 4);
    volatile uint32_t *ph_data = ph + (DATA_OFFSET / 4);

    const uint32_t pb_mask = (1U << 0) | (1U << 1) | (1U << 2) | (1U << 3);
    const uint32_t pc_mask = (1U << 0) | (1U << 1) | (1U << 2) | (1U << 3) | (1U << 4) | (1U << 7) | (1U << 17);
    const uint32_t ph_mask = (1U << 4);

    printf("Toggling all 12 BPI-M3 output pins at ~1 kHz (0V - 3.3V).\n");
    printf("Probe Pins: 5, 8, 10, 11, 12, 13, 15, 16, 19, 21, 23, 24. Press Ctrl+C to stop.\n");

    while (keep_running) {
        *pb_data |= pb_mask;
        *pc_data |= pc_mask;
        *ph_data |= ph_mask;
        usleep(500);

        *pb_data &= ~pb_mask;
        *pc_data &= ~pc_mask;
        *ph_data &= ~ph_mask;
        usleep(500);
    }

    *pb_data &= ~pb_mask;
    *pc_data &= ~pc_mask;
    *ph_data &= ~ph_mask;

    printf("\nStopped. All 12 outputs set LOW.\n");
    munmap(map_base, MAP_SIZE);
    close(fd);
    return 0;
}
