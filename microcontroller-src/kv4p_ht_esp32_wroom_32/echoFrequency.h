#pragma once

#include <math.h>
#include <stdlib.h>

inline bool parseEchoFrequency(const char *input, float &frequency) {
  if (!input || !*input) return false;
  char *end = nullptr;
  const float value = strtof(input, &end);
  if (input == end || *end != '\0' || !isfinite(value)) return false;
  frequency = roundf(value * 10000.0f) / 10000.0f;
  return isfinite(frequency);
}
