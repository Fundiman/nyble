#include "nybler/nybler.h"

const char *nybler_version_string(void) {
  return NYBLER_VERSION_STRING;
}

uint32_t nybler_version_number(void) {
  return NYBLER_VERSION_NUMBER;
}

const char *nybler_result_string(NyblerResult result) {
  switch (result) {
    case NYBLER_OK: return "ok";
    case NYBLER_ERROR_INVALID_ARGUMENT: return "invalid argument";
    case NYBLER_ERROR_UNSUPPORTED: return "unsupported";
    case NYBLER_ERROR_OUT_OF_MEMORY: return "out of memory";
    case NYBLER_ERROR_BACKEND_UNAVAILABLE: return "backend unavailable";
    default: return "unknown";
  }
}

const char *nybler_backend_string(NyblerBackend backend) {
  switch (backend) {
    case NYBLER_BACKEND_AUTO: return "auto";
    case NYBLER_BACKEND_MESA_VULKAN: return "vulkan";
    case NYBLER_BACKEND_MESA_GL: return "opengl";
    case NYBLER_BACKEND_NULL: return "null";
    case NYBLER_BACKEND_METAL: return "metal";
    case NYBLER_BACKEND_VULKAN: return "vulkan";
    case NYBLER_BACKEND_SOFTWARE: return "software";
    default: return "unknown";
  }
}
