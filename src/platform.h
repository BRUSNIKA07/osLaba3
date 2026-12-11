
#ifndef PLATFORM_H
#define PLATFORM_H

#include <cstdint>
#include <string>

int64_t mono_ms();
void sleep_ms(int64_t ms);

long get_pid();
std::string time_string();
std::string self_path();

#endif
