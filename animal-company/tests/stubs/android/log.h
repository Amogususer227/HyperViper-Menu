#pragma once
#include <cstdio>
#define ANDROID_LOG_INFO 4
#define ANDROID_LOG_ERROR 6
#define __android_log_print(level, tag, ...) (std::printf("  [log] "), std::printf(__VA_ARGS__), std::printf("\n"))
