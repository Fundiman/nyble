#include "backend_dispatch.h"
#include "internal.h"
#include "shader_bridge.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* A reload is transactional: candidate backend state is built from a candidate
 * module before the public module changes. Only after every dependent pipeline
 * succeeds do we swap module contents and pipeline backends. Callers must not
 * record or submit commands concurrently. */

typedef struct NyblerReloadRecord {
  int compute;
  void *pipeline;
  void *new_backend;
  char *new_vertex_glsl;
  size_t new_vertex_glsl_size;
  char *new_fragment_glsl;
  size_t new_fragment_glsl_size;
} NyblerReloadRecord;

static NyblerResult nybler_reload_add_record(
  NyblerReloadRecord **records,
  size_t *count,
  size_t *capacity,
  NyblerReloadRecord *record
) {
  NyblerReloadRecord *grown;
  size_t next;

  if (*count < *capacity) {
    (*records)[(*count)++] = *record;
    return NYBLER_OK;
  }
  next = *capacity ? *capacity * 2 : 8;
  if (next <= *capacity || next > SIZE_MAX / sizeof(*grown)) {
    return NYBLER_ERROR_OUT_OF_MEMORY;
  }
  grown = (NyblerReloadRecord *)realloc(
    *records, next * sizeof(*grown));
  if (!grown) return NYBLER_ERROR_OUT_OF_MEMORY;
  *records = grown;
  *capacity = next;
  (*records)[(*count)++] = *record;
  return NYBLER_OK;
}

static void nybler_reload_free_glsl(NyblerReloadRecord *record) {
  if (!record) return;
  free(record->new_vertex_glsl);
  free(record->new_fragment_glsl);
  record->new_vertex_glsl = NULL;
  record->new_vertex_glsl_size = 0;
  record->new_fragment_glsl = NULL;
  record->new_fragment_glsl_size = 0;
}

static void nybler_reload_destroy_new_backend(NyblerReloadRecord *record) {
  if (!record || !record->pipeline || !record->new_backend) return;

  if (record->compute) {
    NyblerComputePipeline dummy =
      *(NyblerComputePipeline *)record->pipeline;
    dummy.backend = record->new_backend;
    nybler_backend_destroy_compute_pipeline(&dummy);
  } else {
    NyblerRenderPipeline dummy = *(NyblerRenderPipeline *)record->pipeline;
    dummy.backend = record->new_backend;
    nybler_backend_destroy_pipeline(&dummy);
  }
  record->new_backend = NULL;
}

static void nybler_reload_abort(
  NyblerReloadRecord *records,
  size_t record_count
) {
  size_t i;

  for (i = 0; i < record_count; ++i) {
    nybler_reload_destroy_new_backend(&records[i]);
    nybler_reload_free_glsl(&records[i]);
  }
}

static void nybler_reload_commit(
  NyblerReloadRecord *records,
  size_t record_count
) {
  size_t i;

  for (i = 0; i < record_count; ++i) {
    NyblerReloadRecord *record = &records[i];

    if (record->compute) {
      NyblerComputePipeline *pipeline =
        (NyblerComputePipeline *)record->pipeline;
      NyblerComputePipeline old = *pipeline;
      old.backend = pipeline->backend;
      pipeline->backend = record->new_backend;
      record->new_backend = NULL;
      nybler_backend_destroy_compute_pipeline(&old);
    } else {
      NyblerRenderPipeline *pipeline =
        (NyblerRenderPipeline *)record->pipeline;
      NyblerRenderPipeline old = *pipeline;
      old.backend = pipeline->backend;
      old.vertex_glsl = pipeline->vertex_glsl;
      old.vertex_glsl_size = pipeline->vertex_glsl_size;
      old.fragment_glsl = pipeline->fragment_glsl;
      old.fragment_glsl_size = pipeline->fragment_glsl_size;
      pipeline->backend = record->new_backend;
      pipeline->vertex_glsl = record->new_vertex_glsl;
      pipeline->vertex_glsl_size = record->new_vertex_glsl_size;
      pipeline->fragment_glsl = record->new_fragment_glsl;
      pipeline->fragment_glsl_size = record->new_fragment_glsl_size;
      record->new_backend = NULL;
      record->new_vertex_glsl = NULL;
      record->new_vertex_glsl_size = 0;
      record->new_fragment_glsl = NULL;
      record->new_fragment_glsl_size = 0;
      nybler_backend_destroy_pipeline(&old);
      free(old.vertex_glsl);
      free(old.fragment_glsl);
    }
  }
}

uint32_t nybler_shader_module_get_version(
  const NyblerShaderModule *module
) {
  return module ? module->generation : 0;
}

NyblerResult nybler_shader_module_reload(
  NyblerShaderModule *module,
  const NyblerShaderReloadDescriptor *descriptor,
  uint32_t *out_version,
  char **out_error
) {
  NyblerShaderModule candidate;
  NyblerReloadRecord *records = NULL;
  size_t record_count = 0;
  size_t record_capacity = 0;
  uint8_t *spirv = NULL;
  size_t spirv_size = 0;
  uint8_t *source_copy = NULL;
  char *label_copy = NULL;
  uint8_t *old_code;
  size_t old_code_size;
  uint8_t *old_source;
  size_t old_source_size;
  char *old_label;
  NyblerResult result;
  size_t i;

  if (!module || !descriptor) return NYBLER_ERROR_INVALID_ARGUMENT;
  if (out_version) *out_version = module->generation;
  if (out_error) *out_error = NULL;
  if (descriptor->version != 1 ||
      descriptor->flags & ~NYBLER_SHADER_RELOAD_FLAG_VALIDATE_ONLY ||
      descriptor->format != NYBLER_SHADER_FORMAT_WGSL ||
      !descriptor->source || descriptor->source_size == 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (module->generation == UINT32_MAX) return NYBLER_ERROR_UNSUPPORTED;

  result = nybler_tint_compile(
    NYBLER_SHADER_FORMAT_WGSL,
    descriptor->source,
    descriptor->source_size,
    NYBLER_SHADER_FORMAT_SPIRV,
    &spirv,
    &spirv_size,
    out_error);
  if (result != NYBLER_OK) goto fail;
  result = nybler_spirv_validate(spirv, spirv_size, out_error);
  if (result != NYBLER_OK) goto fail;

  if (descriptor->flags & NYBLER_SHADER_RELOAD_FLAG_VALIDATE_ONLY) {
    result = NYBLER_OK;
    goto fail;
  }

  source_copy = (uint8_t *)malloc(
    descriptor->source_size ? descriptor->source_size : 1);
  if (!source_copy) {
    result = NYBLER_ERROR_OUT_OF_MEMORY;
    goto fail;
  }
  if (descriptor->source_size) {
    memcpy(source_copy, descriptor->source, descriptor->source_size);
  }
  if (descriptor->label) {
    label_copy = nybler_internal_duplicate_string(descriptor->label);
    if (!label_copy) {
      result = NYBLER_ERROR_OUT_OF_MEMORY;
      goto fail;
    }
  }

  candidate = *module;
  candidate.code = spirv;
  candidate.code_size = spirv_size;
  candidate.source = source_copy;
  candidate.source_size = descriptor->source_size;
  candidate.label = label_copy ? label_copy : module->label;
  candidate.generation = module->generation + 1;

  for (i = 0; i < module->device->render_pipeline_count; ++i) {
    NyblerRenderPipeline *pipeline = module->device->render_pipelines[i];
    NyblerRenderPipeline preview;
    NyblerReloadRecord record;

    if (pipeline->vertex_module != module &&
        pipeline->fragment_module != module) {
      continue;
    }

    memset(&record, 0, sizeof(record));
    result = nybler_reload_add_record(
      &records, &record_count, &record_capacity, &record);
    if (result != NYBLER_OK) goto fail;

    preview = *pipeline;
    preview.backend = NULL;
    preview.vertex_glsl = NULL;
    preview.vertex_glsl_size = 0;
    preview.fragment_glsl = NULL;
    preview.fragment_glsl_size = 0;
    if (pipeline->vertex_module == module) preview.vertex_module = &candidate;
    if (pipeline->fragment_module == module) preview.fragment_module = &candidate;

    result = nybler_backend_create_pipeline(module->device, &preview);
    record.pipeline = pipeline;
    record.new_backend = preview.backend;
    record.new_vertex_glsl = preview.vertex_glsl;
    record.new_vertex_glsl_size = preview.vertex_glsl_size;
    record.new_fragment_glsl = preview.fragment_glsl;
    record.new_fragment_glsl_size = preview.fragment_glsl_size;
    records[record_count - 1] = record;
    if (result != NYBLER_OK) goto fail;
  }

  for (i = 0; i < module->device->compute_pipeline_count; ++i) {
    NyblerComputePipeline *pipeline = module->device->compute_pipelines[i];
    NyblerComputePipeline preview;
    NyblerReloadRecord record;

    if (pipeline->module != module) continue;

    memset(&record, 0, sizeof(record));
    result = nybler_reload_add_record(
      &records, &record_count, &record_capacity, &record);
    if (result != NYBLER_OK) goto fail;

    preview = *pipeline;
    preview.backend = NULL;
    preview.module = &candidate;
    result = nybler_backend_create_compute_pipeline(
      module->device, &preview);
    record.compute = 1;
    record.pipeline = pipeline;
    record.new_backend = preview.backend;
    records[record_count - 1] = record;
    if (result != NYBLER_OK) goto fail;
  }

  old_code = module->code;
  old_code_size = module->code_size;
  old_source = module->source;
  old_source_size = module->source_size;
  old_label = label_copy ? module->label : NULL;

  module->code = spirv;
  module->code_size = spirv_size;
  module->source = source_copy;
  module->source_size = descriptor->source_size;
  if (label_copy) module->label = label_copy;
  module->generation = candidate.generation;
  spirv = NULL;
  spirv_size = 0;
  source_copy = NULL;
  label_copy = NULL;

  nybler_reload_commit(records, record_count);
  if (out_version) *out_version = module->generation;

  free(old_code);
  (void)old_code_size;
  free(old_source);
  (void)old_source_size;
  free(old_label);
  free(records);
  return NYBLER_OK;

fail:
  nybler_reload_abort(records, record_count);
  free(records);
  free(label_copy);
  free(source_copy);
  nybler_shader_code_release(spirv);
  return result;
}
