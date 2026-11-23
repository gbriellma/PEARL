#pragma once
#include <cstdint>
using absolute_time_t = uint64_t;
inline uint64_t fake_us = 0;
inline absolute_time_t get_absolute_time() { return fake_us; }
inline uint32_t to_ms_since_boot(absolute_time_t t) { return t / 1000; }
inline absolute_time_t make_timeout_time_ms(uint32_t ms) { return fake_us + ms * 1000ull; }
inline bool time_reached(absolute_time_t t) { fake_us += 100; return fake_us >= t; }
inline void sleep_ms(uint32_t ms) { fake_us += ms * 1000ull; }
inline void sleep_us(uint64_t us) { fake_us += us; }
