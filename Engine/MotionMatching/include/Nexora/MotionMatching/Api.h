#pragma once
#if defined(NEXORA_MOTION_MATCHING_STATIC)
#define NEXORA_MOTION_MATCHING_API
#elif defined(_WIN32)
#if defined(NEXORA_MOTION_MATCHING_EXPORTS)
#define NEXORA_MOTION_MATCHING_API __declspec(dllexport)
#else
#define NEXORA_MOTION_MATCHING_API __declspec(dllimport)
#endif
#else
#define NEXORA_MOTION_MATCHING_API __attribute__((visibility("default")))
#endif
