#ifndef NYBLER_SHADER_BRIDGE_H_
#define NYBLER_SHADER_BRIDGE_H_

#include "nybler/nybler.h"

#ifdef __cplusplus
extern "C" {
#endif

NyblerResult nybler_tint_compile(
  NyblerShaderFormat source_format,
  const void *source,
  size_t source_size,
  NyblerShaderFormat target_format,
  uint8_t **out_code,
  size_t *out_code_size,
  char **out_error
);

/* WGSL binding point -> flat GLSL binding number, plus the WebGPU binding
 * type so Tint can name combined texture/sampler uniforms deterministically. */
typedef struct NyblerGlslBinding {
  uint32_t group;
  uint32_t binding;
  uint32_t glsl_binding;
  NyblerBindingType type;
} NyblerGlslBinding;

typedef enum NyblerGlslStage {
  NYBLER_GLSL_STAGE_UNKNOWN = 0,
  NYBLER_GLSL_STAGE_VERTEX,
  NYBLER_GLSL_STAGE_FRAGMENT
} NyblerGlslStage;

/* Flat slot assignment used when lowering WGSL bindings to GLSL or MSL. */
typedef struct NyblerShaderBinding {
  uint32_t group;
  uint32_t binding;
  uint32_t slot;
  NyblerBindingType type;
} NyblerShaderBinding;

/* Generate MSL for one pipeline entry point with deterministic resource slots. */
NyblerResult nybler_tint_translate_msl(
  const void *source,
  size_t source_size,
  const char *entry_point,
  const NyblerShaderBinding *bindings,
  size_t binding_count,
  uint8_t **out_code,
  size_t *out_code_size,
  char **out_error
);

/* Validate a SPIR-V binary with Tint/SPIRV-Tools before a backend consumes it. */
NyblerResult nybler_spirv_validate(
  const void *code,
  size_t code_size,
  char **out_error
);

/* Generate GLSL ES 300 for one pipeline entry point. Unlike the standalone
 * compiler, this uses the pipeline's entry point name and binds every WGSL
 * resource at the flat binding number assigned by the pipeline layout. */
NyblerResult nybler_tint_translate_glsl(
  const void *source,
  size_t source_size,
  const char *entry_point,
  NyblerGlslStage stage,
  const NyblerGlslBinding *bindings,
  size_t binding_count,
  uint8_t **out_code,
  size_t *out_code_size,
  char **out_error
);

#ifdef __cplusplus
}
#endif

#endif /* NYBLER_SHADER_BRIDGE_H_ */
