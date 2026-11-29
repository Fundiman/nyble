#include "nybler/nybler.h"

#include <stdio.h>
#include <string.h>

static int check(int condition, const char *message) {
  if (condition) return 1;
  fprintf(stderr, "shader reload smoke failed: %s\n", message);
  return 0;
}

static const char vertex_wgsl[] =
  "struct VertexOut {\n"
  "  @builtin(position) position : vec4<f32>,\n"
  "  @location(0) color : vec4<f32>,\n"
  "};\n"
  "@vertex\n"
  "fn vs_main(\n"
  "  @location(0) position : vec2<f32>,\n"
  "  @location(1) color : vec4<f32>\n"
  ") -> VertexOut {\n"
  "  var out : VertexOut;\n"
  "  out.position = vec4<f32>(position, 0.0, 1.0);\n"
  "  out.color = color;\n"
  "  return out;\n"
  "}\n";

/* Same entry point and interface, different body: the dependent pipeline must
 * be regenerated from this source when the module reload commits. */
static const char reloaded_vertex_wgsl[] =
  "struct VertexOut {\n"
  "  @builtin(position) position : vec4<f32>,\n"
  "  @location(0) color : vec4<f32>,\n"
  "};\n"
  "@vertex\n"
  "fn vs_main(\n"
  "  @location(0) position : vec2<f32>,\n"
  "  @location(1) color : vec4<f32>\n"
  ") -> VertexOut {\n"
  "  var out : VertexOut;\n"
  "  out.position = vec4<f32>(position, 0.0, 1.0);\n"
  "  out.color = color * 0.5;\n"
  "  return out;\n"
  "}\n";

static const char fragment_wgsl[] =
  "@fragment\n"
  "fn fs_main(@location(0) color : vec4<f32>) -> @location(0) vec4<f32> {\n"
  "  return color;\n"
  "}\n";

static const char invalid_wgsl[] = "fn main() {";

int main(void) {
  NyblerInitOptions options = {1, NYBLER_BACKEND_MESA_GL, 1, NULL};
  NyblerInstance *instance = NULL;
  NyblerAdapter *adapter = NULL;
  NyblerDevice *device = NULL;
  NyblerShaderModule *vertex_module = NULL;
  NyblerShaderModule *fragment_module = NULL;
  NyblerRenderPipeline *pipeline = NULL;
  NyblerColorTargetState target;
  NyblerVertexAttribute attributes[2];
  NyblerRenderPipelineDescriptor pipeline_descriptor;
  NyblerShaderReloadDescriptor reload;
  uint32_t version = 0;
  char *error = NULL;
  int ok = 1;

  if (nybler_init(&options, &instance) != NYBLER_OK ||
      nybler_instance_request_adapter(instance, &adapter) != NYBLER_OK ||
      nybler_adapter_request_device(adapter, &device) != NYBLER_OK) {
    fprintf(stderr, "shader reload smoke skipped: local Mesa GL backend unavailable\n");
    nybler_device_release(device);
    nybler_adapter_release(adapter);
    nybler_shutdown(instance);
    return 0;
  }

  ok = check(
    nybler_shader_module_create(
      device, NYBLER_SHADER_FORMAT_WGSL,
      vertex_wgsl, sizeof(vertex_wgsl) - 1,
      "reload vertex", &vertex_module) == NYBLER_OK,
    "create vertex module"
  ) && ok;
  ok = check(
    nybler_shader_module_create(
      device, NYBLER_SHADER_FORMAT_WGSL,
      fragment_wgsl, sizeof(fragment_wgsl) - 1,
      "reload fragment", &fragment_module) == NYBLER_OK,
    "create fragment module"
  ) && ok;
  if (!vertex_module || !fragment_module) goto done;

  memset(&target, 0, sizeof(target));
  target.format = NYBLER_TEXTURE_FORMAT_RGBA8_UNORM;
  memset(attributes, 0, sizeof(attributes));
  attributes[0].shader_location = 0;
  attributes[0].offset = 0;
  attributes[0].format = NYBLER_VERTEX_FORMAT_FLOAT32X2;
  attributes[1].shader_location = 1;
  attributes[1].offset = 8;
  attributes[1].format = NYBLER_VERTEX_FORMAT_FLOAT32X4;
  memset(&pipeline_descriptor, 0, sizeof(pipeline_descriptor));
  pipeline_descriptor.vertex_module = vertex_module;
  pipeline_descriptor.fragment_module = fragment_module;
  pipeline_descriptor.vertex_entry_point = "vs_main";
  pipeline_descriptor.fragment_entry_point = "fs_main";
  pipeline_descriptor.targets = &target;
  pipeline_descriptor.target_count = 1;
  pipeline_descriptor.topology = NYBLER_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  pipeline_descriptor.vertex_attributes = attributes;
  pipeline_descriptor.vertex_attribute_count = 2;
  pipeline_descriptor.vertex_stride = 24;
  pipeline_descriptor.label = "reload smoke";
  ok = check(
    nybler_device_create_render_pipeline(
      device, &pipeline_descriptor, &pipeline) == NYBLER_OK,
    "create dependent render pipeline"
  ) && ok;
  ok = check(
    nybler_shader_module_get_version(vertex_module) == 1 &&
      nybler_shader_module_get_version(fragment_module) == 1,
    "initial shader generations"
  ) && ok;

  memset(&reload, 0, sizeof(reload));
  reload.version = 0;
  reload.format = NYBLER_SHADER_FORMAT_WGSL;
  reload.source = reloaded_vertex_wgsl;
  reload.source_size = sizeof(reloaded_vertex_wgsl) - 1;
  ok = check(
    nybler_shader_module_reload(vertex_module, &reload, &version, &error) ==
      NYBLER_ERROR_INVALID_ARGUMENT,
    "reject unknown reload version"
  ) && ok;

  memset(&reload, 0, sizeof(reload));
  reload.version = 1;
  reload.flags = 0x8000u;
  reload.format = NYBLER_SHADER_FORMAT_WGSL;
  reload.source = reloaded_vertex_wgsl;
  reload.source_size = sizeof(reloaded_vertex_wgsl) - 1;
  ok = check(
    nybler_shader_module_reload(vertex_module, &reload, &version, &error) ==
      NYBLER_ERROR_INVALID_ARGUMENT,
    "reject unknown reload flags"
  ) && ok;

  memset(&reload, 0, sizeof(reload));
  reload.version = 1;
  reload.format = NYBLER_SHADER_FORMAT_SPIRV;
  reload.source = reloaded_vertex_wgsl;
  reload.source_size = sizeof(reloaded_vertex_wgsl) - 1;
  ok = check(
    nybler_shader_module_reload(vertex_module, &reload, &version, &error) ==
      NYBLER_ERROR_INVALID_ARGUMENT,
    "reject non-WGSL reload source"
  ) && ok;

  memset(&reload, 0, sizeof(reload));
  reload.version = 1;
  reload.flags = NYBLER_SHADER_RELOAD_FLAG_VALIDATE_ONLY;
  reload.format = NYBLER_SHADER_FORMAT_WGSL;
  reload.source = reloaded_vertex_wgsl;
  reload.source_size = sizeof(reloaded_vertex_wgsl) - 1;
  ok = check(
    nybler_shader_module_reload(vertex_module, &reload, &version, &error) ==
      NYBLER_OK,
    "validate-only reload"
  ) && ok;
  ok = check(version == 1 && error == NULL, "validate-only has no diagnostic") && ok;

  memset(&reload, 0, sizeof(reload));
  reload.version = 1;
  reload.flags = NYBLER_SHADER_RELOAD_FLAG_VALIDATE_ONLY;
  reload.format = NYBLER_SHADER_FORMAT_WGSL;
  reload.source = invalid_wgsl;
  reload.source_size = sizeof(invalid_wgsl) - 1;
  ok = check(
    nybler_shader_module_reload(vertex_module, &reload, &version, &error) !=
      NYBLER_OK,
    "reject invalid reload source"
  ) && ok;
  ok = check(error && *error != '\0', "invalid reload diagnostic") && ok;
  ok = check(version == 1, "invalid reload preserves generation") && ok;
  nybler_string_release(error);
  error = NULL;

  memset(&reload, 0, sizeof(reload));
  reload.version = 1;
  reload.format = NYBLER_SHADER_FORMAT_WGSL;
  reload.source = reloaded_vertex_wgsl;
  reload.source_size = sizeof(reloaded_vertex_wgsl) - 1;
  reload.label = "reloaded vertex";
  ok = check(
    nybler_shader_module_reload(vertex_module, &reload, &version, &error) ==
      NYBLER_OK,
    "reload dependent pipeline"
  ) && ok;
  ok = check(version == 2, "reload increments generation") && ok;
  ok = check(
    nybler_shader_module_get_version(vertex_module) == 2 &&
      nybler_shader_module_get_version(fragment_module) == 1,
    "only reloaded module advances"
  ) && ok;

  memset(&reload, 0, sizeof(reload));
  reload.version = 1;
  reload.flags = NYBLER_SHADER_RELOAD_FLAG_VALIDATE_ONLY;
  reload.format = NYBLER_SHADER_FORMAT_WGSL;
  reload.source = reloaded_vertex_wgsl;
  reload.source_size = sizeof(reloaded_vertex_wgsl) - 1;
  ok = check(
    nybler_shader_module_reload(vertex_module, &reload, &version, &error) ==
      NYBLER_OK && version == 2,
    "validate-only reads current generation"
  ) && ok;

done:
  nybler_string_release(error);
  nybler_render_pipeline_release(pipeline);
  nybler_shader_module_release(vertex_module);
  nybler_shader_module_release(fragment_module);
  nybler_device_release(device);
  nybler_adapter_release(adapter);
  nybler_shutdown(instance);
  if (ok) puts("nybler shader reload smoke: validation, generations, and dependent rebuild ok");
  return ok ? 0 : 1;
}
