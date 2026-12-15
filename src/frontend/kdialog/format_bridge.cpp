#include <cstdarg>
#include <cstdio>

#include "xui.h"

extern "C" int printf_sn(char *buffer, size_t size, const char *format, ...) {
  if (!buffer || size == 0 || !format)
    return -1;

  va_list arguments;
  va_start(arguments, format);
  const int result = std::vsnprintf(buffer, size, format, arguments);
  va_end(arguments);
  if (result >= 0 && static_cast<size_t>(result) >= size)
    buffer[size - 1] = '\0';
  return result;
}
