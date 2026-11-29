#include "nybler/nybler.h"

#include <stdio.h>
#include <string.h>

#define NYBLER_TEST_STRINGIFY_IMPL(value) #value
#define NYBLER_TEST_STRINGIFY(value) NYBLER_TEST_STRINGIFY_IMPL(value)
#define NYBLER_TEST_EXPECTED_STRING \
  NYBLER_TEST_STRINGIFY(NYBLER_VERSION_MAJOR) "." \
  NYBLER_TEST_STRINGIFY(NYBLER_VERSION_MINOR) "." \
  NYBLER_TEST_STRINGIFY(NYBLER_VERSION_PATCH)
#define NYBLER_TEST_EXPECTED_NUMBER \
  (((uint32_t)NYBLER_VERSION_MAJOR << 24) | \
   ((uint32_t)NYBLER_VERSION_MINOR << 16) | \
   (uint32_t)NYBLER_VERSION_PATCH)

static int check(int condition, const char *message) {
  if (condition) return 1;
  fprintf(stderr, "version smoke failed: %s\n", message);
  return 0;
}

int main(void) {
  int ok = 1;

  ok = check(
    strcmp(NYBLER_VERSION_STRING, NYBLER_TEST_EXPECTED_STRING) == 0,
    "version string matches numeric macros"
  ) && ok;
  ok = check(
    NYBLER_VERSION_NUMBER == NYBLER_TEST_EXPECTED_NUMBER,
    "version number matches numeric macros"
  ) && ok;
  ok = check(
    strcmp(NYBLER_VERSION_STRING, nybler_version_string()) == 0,
    "compile-time and runtime version strings match"
  ) && ok;
  ok = check(
    NYBLER_VERSION_NUMBER == nybler_version_number(),
    "compile-time and runtime version numbers match"
  ) && ok;

  ok = check(strcmp(nybler_result_string(NYBLER_OK), "ok") == 0, "ok result") && ok;
  ok = check(
    strcmp(nybler_result_string(NYBLER_ERROR_OUT_OF_MEMORY), "out of memory") == 0,
    "out-of-memory result"
  ) && ok;
  ok = check(
    strcmp(nybler_result_string((NyblerResult)99), "unknown") == 0,
    "unknown result"
  ) && ok;

  ok = check(strcmp(nybler_backend_string(NYBLER_BACKEND_AUTO), "auto") == 0, "auto backend") && ok;
  ok = check(
    strcmp(nybler_backend_string(NYBLER_BACKEND_VULKAN), "vulkan") == 0,
    "vulkan backend"
  ) && ok;
  ok = check(
    strcmp(nybler_backend_string(NYBLER_BACKEND_METAL), "metal") == 0,
    "metal backend"
  ) && ok;
  ok = check(
    strcmp(nybler_backend_string((NyblerBackend)99), "unknown") == 0,
    "unknown backend"
  ) && ok;

  printf("nybler version smoke: %s (0x%08x), result/backend diagnostics ok\n",
         nybler_version_string(), (unsigned)nybler_version_number());
  return ok ? 0 : 1;
}
