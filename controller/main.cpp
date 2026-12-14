// main.cpp - Allwinner A83T Bare-Metal GPIO Runner for SarController
#include <iostream>
#include <fstream>
#include <vector>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sched.h>
#include <time.h>
#include "sar_controller.h"

constexpr uint32_t PIO_BASE_ADDR = 0x01C20800;
constexpr uint32_t PAGE_SIZE     = 4096;
constexpr uint32_t PAGE_MASK     = ~(PAGE_SIZE - 1);

enum Port { PB = 1, PC = 2, PD = 3, PI = 4, PG = 6, PH = 7 };

struct GpioPin {
    Port port;
    uint8_t pin;
};

// Verified Banana Pi M3 CON1 40-pin header wiring (100% UNCLAIMED)
constexpr GpioPin PIN_CMP      = { PH, 5 };  // Physical Pin 3  (Input: Comparator)
constexpr GpioPin PIN_MUX_CLK  = { PH, 4 };  // Physical Pin 5  (Output: muxClk)
constexpr GpioPin PIN_IO_CLK   = { PB, 0 };  // Physical Pin 8  (Output: ioClk)
constexpr GpioPin PIN_CM_CLK   = { PB, 1 };  // Physical Pin 10 (Output: cmClk)
constexpr GpioPin PIN_I_CTRL   = { PB, 3 };  // Physical Pin 12 (Output: iCtrl)

// DAC Bits Bit 0 (LSB) through Bit 7 (MSB) -> PCB S8 (LSB) through S1 (MSB)
constexpr GpioPin PIN_DAC[8] = {
    { PC, 3  }, // Bit 0 (LSB, weight 1)   -> S8 - Physical Pin 24
    { PC, 2  }, // Bit 1 (weight 2)        -> S7 - Physical Pin 23
    { PC, 1  }, // Bit 2 (weight 4)        -> S6 - Physical Pin 21
    { PC, 0  }, // Bit 3 (weight 8)        -> S5 - Physical Pin 19
    { PB, 2  }, // Bit 4 (weight 16)       -> S4 - Physical Pin 16
    { PC, 17 }, // Bit 5 (weight 32)       -> S3 - Physical Pin 15
    { PC, 7  }, // Bit 6 (weight 64)       -> S2 - Physical Pin 13
    { PC, 4  }  // Bit 7 (MSB, weight 128) -> S1 - Physical Pin 11
};

volatile uint32_t* gpio_map = nullptr;

void set_pin_mode(GpioPin p, uint32_t mode) {
    uint32_t reg_idx = (p.port * 0x24 + (p.pin / 8) * 4) / 4;
    uint32_t shift   = (p.pin % 8) * 4;
    gpio_map[reg_idx] = (gpio_map[reg_idx] & ~(0x7u << shift)) | ((mode & 0x7u) << shift);
}

inline void write_pin(GpioPin p, bool high) {
    uint32_t data_idx = (p.port * 0x24 + 0x10) / 4;
    if (high)
        gpio_map[data_idx] |= (1u << p.pin);
    else
        gpio_map[data_idx] &= ~(1u << p.pin);
}

inline bool read_pin(GpioPin p) {
    uint32_t data_idx = (p.port * 0x24 + 0x10) / 4;
    return (gpio_map[data_idx] >> p.pin) & 1u;
}

inline double get_now_us() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC_RAW, &ts);
    return (ts.tv_sec * 1e6) + (ts.tv_nsec * 1e-3);
}

void setup_realtime_core(int core_id) {
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core_id, &cpuset);
    if (sched_setaffinity(0, sizeof(cpu_set_t), &cpuset) != 0) {
        std::cerr << "Warning: Could not set CPU affinity.\n";
    }

    struct sched_param param;
    param.sched_priority = 99;
    if (sched_setscheduler(0, SCHED_FIFO, &param) != 0) {
        std::cerr << "Warning: Could not set SCHED_FIFO (run with sudo).\n";
    }
}

struct SampleRecord {
    double timestamp_us;
    uint32_t conversion_num;
    uint8_t channel;
    uint8_t code;
};

int main(int argc, char* argv[]) {
    uint32_t target_conversions = (argc > 1) ? std::stoul(argv[1]) : 10000;

    int mem_fd = open("/dev/mem", O_RDWR | O_SYNC) ;
    if (mem_fd < 0) {
        std::cerr << "Error: Failed to open /dev/mem. Run with sudo.\n";
        return 1;
    }

    uint32_t page_base   = PIO_BASE_ADDR & PAGE_MASK;
    uint32_t page_offset = PIO_BASE_ADDR - page_base;

    void* map_ptr = mmap(nullptr, PAGE_SIZE * 2, PROT_READ | PROT_WRITE, MAP_SHARED, mem_fd, page_base);
    if (map_ptr == MAP_FAILED) {
        std::cerr << "Error: mmap failed.\n";
        close(mem_fd);
        return 1;
    }
    gpio_map = reinterpret_cast<volatile uint32_t*>(reinterpret_cast<uint8_t*>(map_ptr) + page_offset);

    set_pin_mode(PIN_CMP, 0);
    set_pin_mode(PIN_MUX_CLK, 1);
    set_pin_mode(PIN_IO_CLK, 1);
    set_pin_mode(PIN_CM_CLK, 1);
    set_pin_mode(PIN_I_CTRL, 1);
    for (int i = 0; i < 8; ++i) {
        set_pin_mode(PIN_DAC[i], 1);
    }

    setup_realtime_core(3);
    std::vector<SampleRecord> records;
    records.reserve(target_conversions);

    SarController adc;
    double start_us = get_now_us();
    adc.reset(start_us);
    uint32_t prev_count = 0;

    std::cout << "Starting SAR ADC capture for " << target_conversions << " conversions...\n";

    while (adc.conversionCount < target_conversions) {
        double now_us = get_now_us();
        bool cmp_high = read_pin(PIN_CMP);

        adc.update(now_us, cmp_high);

        write_pin(PIN_MUX_CLK, adc.muxClk);
        write_pin(PIN_IO_CLK,  adc.ioClk);
        write_pin(PIN_CM_CLK,  adc.cmClk);
        write_pin(PIN_I_CTRL,  adc.iCtrl);

        for (int bit = 0; bit < 8; ++bit) {
            write_pin(PIN_DAC[bit], (adc.dacBits >> bit) & 1u);
        }

        if (adc.conversionCount != prev_count) {
            prev_count = adc.conversionCount;
            records.push_back({
                now_us - start_us,
                adc.conversionCount,
                static_cast<uint8_t>(adc.lastChannel),
                adc.lastCode
            });
        }
    }

    std::ofstream csv("hardware_adc_data.csv");
    csv << "Timestamp_us,Conversion_Num,Channel,Code\n";
    for (const auto& r : records) {
        csv << r.timestamp_us << ","
            << r.conversion_num << ","
            << static_cast<int>(r.channel) << ","
            << static_cast<int>(r.code) << "\n";
    }
    csv.close();

    std::cout << "Done! Saved " << records.size() << " conversions to hardware_adc_data.csv\n";

    munmap(map_ptr, PAGE_SIZE * 2);
    close(mem_fd);
    return 0;
}
