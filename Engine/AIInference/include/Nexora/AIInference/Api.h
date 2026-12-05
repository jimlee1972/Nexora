#pragma once

#if defined(_WIN32)
#if defined(NEXORA_AI_INFERENCE_STATIC)
#define NEXORA_AI_INFERENCE_API
#elif defined(NEXORA_AI_INFERENCE_EXPORTS)
#define NEXORA_AI_INFERENCE_API __declspec(dllexport)
#else
#define NEXORA_AI_INFERENCE_API __declspec(dllimport)
#endif
#else
#define NEXORA_AI_INFERENCE_API __attribute__((visibility("default")))
#endif
