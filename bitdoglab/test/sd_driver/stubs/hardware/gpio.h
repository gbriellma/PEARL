#pragma once
constexpr bool GPIO_OUT = true, GPIO_IN = false;
inline void gpio_init(unsigned) {}
inline void gpio_set_dir(unsigned, bool) {}
inline void gpio_put(unsigned, bool) {}
inline void gpio_set_pulls(unsigned, bool, bool) {}
inline int gpio_get(unsigned) { return 1; }
