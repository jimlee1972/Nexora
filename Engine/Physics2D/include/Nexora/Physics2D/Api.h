#pragma once
#if defined(NEXORA_PHYSICS2D_STATIC)
#define NEXORA_PHYSICS2D_API
#elif defined(_WIN32)
#if defined(NEXORA_PHYSICS2D_EXPORTS)
#define NEXORA_PHYSICS2D_API __declspec(dllexport)
#else
#define NEXORA_PHYSICS2D_API __declspec(dllimport)
#endif
#else
#define NEXORA_PHYSICS2D_API __attribute__((visibility("default")))
#endif
