#include "shader_bridge.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "src/tint/api/tint.h"
#include "src/tint/lang/glsl/writer/common/options.h"
#include "src/tint/lang/glsl/writer/writer.h"
#include "src/tint/lang/msl/writer/writer.h"
#include "src/tint/lang/spirv/validate/validate.h"
#include "src/tint/lang/spirv/writer/writer.h"
#include "src/tint/lang/wgsl/ast/identifier.h"
#include "src/tint/lang/wgsl/ast/module.h"
#include "src/tint/lang/wgsl/ast/transform/manager.h"
#include "src/tint/lang/wgsl/ast/transform/renamer.h"
#include "src/tint/lang/wgsl/reader/reader.h"
#include "src/tint/utils/diagnostic/diagnostic.h"

namespace {

struct TintRuntime {
  TintRuntime() { tint::Initialize(); }
  ~TintRuntime() { tint::Shutdown(); }
};

TintRuntime& Runtime() {
  static TintRuntime runtime;
  return runtime;
}

void SetError(char **out_error, const std::string &message) {
  if (!out_error || *out_error) return;
  size_t length = message.size();
  char *copy = static_cast<char *>(malloc(length + 1));
  if (!copy) return;
  memcpy(copy, message.c_str(), length + 1);
  *out_error = copy;
}

uint8_t *CopyBytes(const void *data, size_t size) {
  uint8_t *copy = static_cast<uint8_t *>(malloc(size ? size : 1));
  if (!copy) return nullptr;
  if (size) memcpy(copy, data, size);
  return copy;
}

size_t FirstNonSpace(const std::string &text, size_t offset) {
  while (offset < text.size() &&
         std::isspace(static_cast<unsigned char>(text[offset]))) {
    ++offset;
  }
  return offset;
}

bool IsIdentifierChar(char value) {
  unsigned char byte = static_cast<unsigned char>(value);
  return std::isalnum(byte) != 0 || value == '_';
}

bool TokenAt(const std::string &text, size_t offset, const char *token) {
  size_t length = std::strlen(token);

  if (text.compare(offset, length, token) != 0) return false;
  if (offset + length == text.size()) return true;
  char next = text[offset + length];
  return !std::isalnum(static_cast<unsigned char>(next)) && next != '_';
}

/* Skip interpolation/storage qualifiers between `layout(...)` and `in`/`out`. */
size_t AfterLayoutQualifiers(const std::string &line, size_t offset) {
  static const char *const qualifiers[] = {
    "flat", "smooth", "noperspective", "centroid", "sample", "invariant"
  };

  for (;;) {
    size_t i;
    size_t qualifier_length = 0;

    for (i = 0; i < sizeof(qualifiers) / sizeof(qualifiers[0]); ++i) {
      if (TokenAt(line, offset, qualifiers[i])) {
        qualifier_length = std::strlen(qualifiers[i]);
        break;
      }
    }
    if (!qualifier_length) return offset;
    offset += qualifier_length;
    offset = FirstNonSpace(line, offset);
  }
}

bool InterstageDeclaration(
  const std::string &line,
  uint32_t *location,
  std::string *name,
  bool *is_input,
  size_t *direction_offset
) {
  size_t indent_end = FirstNonSpace(line, 0);
  size_t equal;
  size_t close;
  size_t end;
  size_t start;
  char *parse_end = NULL;
  unsigned long parsed;

  if (indent_end == line.size() || !TokenAt(line, indent_end, "layout")) {
    return false;
  }
  equal = line.find('=', indent_end);
  close = line.find(')', indent_end);
  if (equal == std::string::npos || close == std::string::npos ||
      equal > close) {
    return false;
  }
  parsed = std::strtoul(line.c_str() + equal + 1, &parse_end, 10);
  if (parse_end == line.c_str() + equal + 1) return false;

  *direction_offset = AfterLayoutQualifiers(line, FirstNonSpace(line, close + 1));
  if (TokenAt(line, *direction_offset, "in")) {
    *is_input = true;
  } else if (TokenAt(line, *direction_offset, "out")) {
    *is_input = false;
  } else {
    return false;
  }

  end = line.find(';', *direction_offset);
  if (end == std::string::npos) return false;
  while (end > *direction_offset &&
         std::isspace(static_cast<unsigned char>(line[end - 1]))) {
    --end;
  }
  start = end;
  while (start > *direction_offset && IsIdentifierChar(line[start - 1])) {
    --start;
  }
  if (start == end) return false;
  *location = (uint32_t)parsed;
  *name = line.substr(start, end - start);
  return true;
}

void ReplaceIdentifier(
  std::string *text,
  const std::string &from,
  const std::string &to
) {
  size_t offset = 0;

  while ((offset = text->find(from, offset)) != std::string::npos) {
    bool before = offset == 0 || !IsIdentifierChar((*text)[offset - 1]);
    size_t end = offset + from.size();
    bool after = end == text->size() || !IsIdentifierChar((*text)[end]);

    if (before && after) {
      text->replace(offset, from.size(), to);
      offset += to.size();
    } else {
      offset = end;
    }
  }
}

/* GLSL ES 300 does not allow `layout(binding = N)` on buffers or samplers;
 * those bindings are set through GL binding points instead. Keep the number in
 * a trailing comment so the Mesa backend can still recover it, then remove the
 * qualifier from the source handed to the GLSL compiler. */
std::string StripLayoutBindings(const std::string &source) {
  std::string result;
  size_t offset = 0;

  while (offset <= source.size()) {
    size_t end = source.find('\n', offset);
    std::string line = end == std::string::npos
      ? source.substr(offset)
      : source.substr(offset, end - offset);
    size_t layout = line.find("layout(");

    if (layout != std::string::npos) {
      size_t close = line.find(')', layout);
      if (close != std::string::npos) {
        std::string inside = line.substr(layout + 7, close - (layout + 7));
        size_t token_offset = 0;
        std::string rebuilt;
        uint32_t binding = 0;
        bool found = false;

        for (;;) {
          size_t comma = inside.find(',', token_offset);
          std::string token = comma == std::string::npos
            ? inside.substr(token_offset)
            : inside.substr(token_offset, comma - token_offset);
          size_t first = token.find_first_not_of(" \t");
          size_t last = token.find_last_not_of(" \t");

          if (first != std::string::npos) {
            std::string trimmed = token.substr(first, last - first + 1);
            if (trimmed.compare(0, 7, "binding") == 0 &&
                (trimmed.size() == 7 || !IsIdentifierChar(trimmed[7]))) {
              size_t equal = trimmed.find('=');
              char *parse_end = NULL;
              unsigned long value = equal == std::string::npos
                ? 0
                : std::strtoul(trimmed.c_str() + equal + 1, &parse_end, 10);
              if (equal != std::string::npos &&
                  parse_end != trimmed.c_str() + equal + 1) {
                binding = static_cast<uint32_t>(value);
                found = true;
              }
            } else {
              if (!rebuilt.empty()) rebuilt += ", ";
              rebuilt += trimmed;
            }
          }
          if (comma == std::string::npos) break;
          token_offset = comma + 1;
        }

        if (found) {
          line.replace(layout + 7, close - (layout + 7), rebuilt);
          line += " // nybler_binding " + std::to_string(binding);
        }
      }
    }

    result += line;
    if (end == std::string::npos) break;
    result += '\n';
    offset = end + 1;
  }
  return result;
}

/* GLSL ES 300 allows explicit locations on vertex inputs and fragment outputs,
 * but rejects them on inter-stage variables. Tint also gives the two stages
 * different generated names for the same varying, so canonicalize the names by
 * location before dropping the qualifier. */
std::string NormalizeGlsl(const std::string &source, NyblerGlslStage stage) {
  bool strip_input = stage == NYBLER_GLSL_STAGE_FRAGMENT;
  bool strip_output = stage == NYBLER_GLSL_STAGE_VERTEX;
  std::vector<std::pair<std::string, std::string> > renames;
  std::string result;
  size_t offset = 0;

  if (!strip_input && !strip_output) return source;
  while (offset <= source.size()) {
    size_t end = source.find('\n', offset);
    std::string line = end == std::string::npos
      ? source.substr(offset)
      : source.substr(offset, end - offset);
    uint32_t location = 0;
    std::string name;
    bool is_input = false;
    size_t direction_offset = 0;

    if (InterstageDeclaration(
          line, &location, &name, &is_input, &direction_offset) &&
        ((strip_input && is_input) || (strip_output && !is_input))) {
      std::string canonical = "nybler_varying_" + std::to_string(location);
      if (name != canonical) renames.push_back(std::make_pair(name, canonical));
    }
    if (end == std::string::npos) break;
    offset = end + 1;
  }

  std::string named = source;
  for (size_t i = 0; i < renames.size(); ++i) {
    ReplaceIdentifier(&named, renames[i].first, renames[i].second);
  }

  offset = 0;
  while (offset <= named.size()) {
    size_t end = named.find('\n', offset);
    std::string line = end == std::string::npos
      ? named.substr(offset)
      : named.substr(offset, end - offset);
    uint32_t location = 0;
    std::string name;
    bool is_input = false;
    size_t direction_offset = 0;

    if (InterstageDeclaration(
          line, &location, &name, &is_input, &direction_offset) &&
        ((strip_input && is_input) || (strip_output && !is_input))) {
      size_t indent_end = FirstNonSpace(line, 0);
      line = line.substr(0, indent_end) + line.substr(direction_offset);
    }
    result += line;
    if (end == std::string::npos) break;
    result += '\n';
    offset = end + 1;
  }
  return result;
}

NyblerResult TranslateGlsl(
  const void *source,
  size_t source_size,
  const char *entry_point,
  NyblerGlslStage stage,
  const NyblerGlslBinding *bindings,
  size_t binding_count,
  uint8_t **out_code,
  size_t *out_code_size,
  char **out_error
) {
  Runtime();

  std::string text(
    static_cast<const char *>(source),
    static_cast<const char *>(source) + source_size
  );
  tint::Source::File file("nybler.wgsl", text);
  tint::wgsl::reader::Options parse_options;
  parse_options.allowed_features = tint::wgsl::AllowedFeatures::Everything();
  auto program = tint::wgsl::reader::Parse(&file, parse_options);
  if (!program.IsValid()) {
    SetError(out_error, program.Diagnostics().Str());
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  /* Tint's GLSL writer does not rename WGSL identifiers that collide with GLSL
   * keywords. Run its dedicated renamer first, as the GLSL writer test helper
   * does, so arbitrary valid WGSL can be translated. */
  tint::ast::transform::Manager rename_manager;
  tint::ast::transform::DataMap rename_inputs;
  tint::ast::transform::DataMap rename_outputs;
  rename_inputs.Add<tint::ast::transform::Renamer::Config>(
    tint::ast::transform::Renamer::Target::kGlslKeywords,
    /* preserve_unicode */ false);
  rename_manager.Add<tint::ast::transform::Renamer>();
  auto renamed = rename_manager.Run(program, rename_inputs, rename_outputs);
  if (!renamed.IsValid()) {
    SetError(out_error, renamed.Diagnostics().Str());
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  std::string target_entry = entry_point ? entry_point : "main";
  if (auto *remapped = rename_outputs.Get<tint::ast::transform::Renamer::Data>()) {
    auto found = remapped->remappings.find(target_entry);
    if (found != remapped->remappings.end()) target_entry = found->second;
  }

  tint::glsl::writer::Options glsl_options;
  /* Mesa's local GLES context is version 3.0, so emit "#version 300 es".
   * Tint encodes the version as major followed by minor followed by "0". */
  glsl_options.version = tint::glsl::writer::Version(
    tint::glsl::writer::Version::Standard::kES, 3, 0);
  if (bindings) {
    for (size_t i = 0; i < binding_count; ++i) {
      glsl_options.binding_remapper_options.binding_points.emplace(
        tint::BindingPoint{bindings[i].group, bindings[i].binding},
        tint::BindingPoint{0, bindings[i].glsl_binding});
    }

    /* Name every combined texture/sampler pair from its WebGPU bindings. The
     * Mesa backend parses these names so it can bind the right texture rather
     * than relying on bind-group entry order. */
    tint::glsl::writer::CombinedTextureSamplerInfo combined;
    for (size_t texture = 0; texture < binding_count; ++texture) {
      if (bindings[texture].type != NYBLER_BINDING_TYPE_TEXTURE &&
          bindings[texture].type != NYBLER_BINDING_TYPE_STORAGE_TEXTURE) {
        continue;
      }
      for (size_t sampler = 0; sampler < binding_count; ++sampler) {
        if (bindings[sampler].type != NYBLER_BINDING_TYPE_SAMPLER &&
            bindings[sampler].type != NYBLER_BINDING_TYPE_COMPARISON_SAMPLER) {
          continue;
        }
        std::string name = "nybler_sampler_" +
          std::to_string(bindings[texture].binding) + "_" +
          std::to_string(bindings[sampler].binding);
        combined.emplace(
          tint::glsl::writer::binding::CombinedTextureSamplerPair{
            tint::BindingPoint{bindings[texture].group, bindings[texture].binding},
            tint::BindingPoint{bindings[sampler].group, bindings[sampler].binding}},
          name);
      }
    }
    if (!combined.empty()) {
      glsl_options.combined_samplers_info =
        tint::glsl::writer::CombineSamplersInfo(
          std::move(combined), tint::BindingPoint{0, 0xffffffffu});
    }
  }

  /* The IR GLSL printer in this Tint snapshot is incomplete; the AST path is
   * the supported generator and is what the Tint CLI uses. */
  auto output = tint::glsl::writer::Generate(
    renamed, glsl_options, target_entry);
  if (output != tint::Success) {
    SetError(out_error, output.Failure().reason.Str());
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  std::string glsl = StripLayoutBindings(NormalizeGlsl(output->glsl, stage));
  /* Mesa consumes GLSL as a C string; keep the reported size exact while
   * storing a terminating byte that is not part of the shader source. */
  uint8_t *code = static_cast<uint8_t *>(malloc(glsl.size() + 1));
  if (!code) return NYBLER_ERROR_OUT_OF_MEMORY;
  if (!glsl.empty()) memcpy(code, glsl.data(), glsl.size());
  code[glsl.size()] = '\0';
  *out_code = code;
  *out_code_size = glsl.size();
  return NYBLER_OK;
}

NyblerResult ValidateSpirv(
  const void *code,
  size_t code_size,
  char **out_error
) {
  if (!code || code_size < 16 || code_size % 4 != 0) {
    SetError(out_error, "SPIR-V validation requires a non-empty 32-bit module");
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  Runtime();
  auto result = tint::spirv::validate::Validate(
    tint::Slice<const uint32_t>(
      reinterpret_cast<const uint32_t *>(code), code_size / sizeof(uint32_t)),
    SPV_ENV_VULKAN_1_1);
  if (result != tint::Success) {
    SetError(out_error, result.Failure().reason.Str());
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  return NYBLER_OK;
}

NyblerResult TranslateMsl(
  const void *source,
  size_t source_size,
  const char *entry_point,
  const NyblerShaderBinding *bindings,
  size_t binding_count,
  uint8_t **out_code,
  size_t *out_code_size,
  char **out_error
) {
  Runtime();

  std::string text(
    static_cast<const char *>(source),
    static_cast<const char *>(source) + source_size
  );
  tint::Source::File file("nybler.wgsl", text);
  tint::wgsl::reader::Options options;
  options.allowed_features = tint::wgsl::AllowedFeatures::Everything();

  /* Validate the requested entry point against WGSL declarations rather than
   * looking for its text in the generated MSL, which would accept comments or
   * unrelated identifiers. */
  auto program = tint::wgsl::reader::Parse(&file, options);
  if (!program.IsValid()) {
    SetError(out_error, program.Diagnostics().Str());
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  if (entry_point && *entry_point) {
    bool found = false;
    for (const auto *function : program.AST().Functions()) {
      if (function && function->IsEntryPoint() && function->name &&
          function->name->symbol.Name() == entry_point) {
        found = true;
        break;
      }
    }
    if (!found) {
      SetError(out_error, "WGSL module has no entry point named '" +
                            std::string(entry_point) + "'");
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
  }

  auto ir = tint::wgsl::reader::WgslToIR(&file, options);
  if (ir != tint::Success) {
    SetError(out_error, ir.Failure().reason.Str());
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  tint::msl::writer::Options msl_options;
  if (bindings) {
    for (size_t i = 0; i < binding_count; ++i) {
      tint::BindingPoint point{bindings[i].group, bindings[i].binding};
      switch (bindings[i].type) {
        case NYBLER_BINDING_TYPE_UNIFORM_BUFFER:
          msl_options.bindings.uniform[point] =
            tint::msl::writer::binding::Uniform{bindings[i].slot};
          break;
        case NYBLER_BINDING_TYPE_STORAGE_BUFFER:
        case NYBLER_BINDING_TYPE_READ_ONLY_STORAGE_BUFFER:
          msl_options.bindings.storage[point] =
            tint::msl::writer::binding::Storage{bindings[i].slot};
          break;
        case NYBLER_BINDING_TYPE_SAMPLER:
        case NYBLER_BINDING_TYPE_COMPARISON_SAMPLER:
          msl_options.bindings.sampler[point] =
            tint::msl::writer::binding::Sampler{bindings[i].slot};
          break;
        case NYBLER_BINDING_TYPE_TEXTURE:
          msl_options.bindings.texture[point] =
            tint::msl::writer::binding::Texture{bindings[i].slot};
          break;
        case NYBLER_BINDING_TYPE_STORAGE_TEXTURE:
          msl_options.bindings.storage_texture[point] =
            tint::msl::writer::binding::StorageTexture{bindings[i].slot};
          break;
        default:
          break;
      }
    }
  }

  auto output = tint::msl::writer::Generate(ir.Get(), msl_options);
  if (output != tint::Success) {
    SetError(out_error, output.Failure().reason.Str());
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  uint8_t *code = CopyBytes(output->msl.data(), output->msl.size());
  if (!code) return NYBLER_ERROR_OUT_OF_MEMORY;
  *out_code = code;
  *out_code_size = output->msl.size();
  return NYBLER_OK;
}

NyblerResult CompileWgsl(
  const void *source,
  size_t source_size,
  NyblerShaderFormat target,
  uint8_t **out_code,
  size_t *out_code_size,
  char **out_error
) {
  Runtime();

  std::string text(
    static_cast<const char *>(source),
    static_cast<const char *>(source) + source_size
  );
  tint::Source::File file("nybler.wgsl", text);

  tint::wgsl::reader::Options options;
  options.allowed_features = tint::wgsl::AllowedFeatures::Everything();
  auto ir = tint::wgsl::reader::WgslToIR(&file, options);
  if (ir != tint::Success) {
    SetError(out_error, ir.Failure().reason.Str());
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  if (target == NYBLER_SHADER_FORMAT_SPIRV) {
    tint::spirv::writer::Options spirv_options;
    auto output = tint::spirv::writer::Generate(ir.Get(), spirv_options);
    if (output != tint::Success) {
      SetError(out_error, output.Failure().reason.Str());
      return NYBLER_ERROR_INVALID_ARGUMENT;
    }
    size_t size = output->spirv.size() * sizeof(uint32_t);
    NyblerResult validation = ValidateSpirv(output->spirv.data(), size, out_error);
    if (validation != NYBLER_OK) return validation;
    uint8_t *code = CopyBytes(output->spirv.data(), size);
    if (!code) return NYBLER_ERROR_OUT_OF_MEMORY;
    *out_code = code;
    *out_code_size = size;
    return NYBLER_OK;
  }

  if (target == NYBLER_SHADER_FORMAT_GLSL) {
    return TranslateGlsl(
      source, source_size, "main", NYBLER_GLSL_STAGE_UNKNOWN, NULL, 0,
      out_code, out_code_size, out_error);
  }

  if (target == NYBLER_SHADER_FORMAT_WGSL) {
    uint8_t *code = CopyBytes(text.data(), text.size());
    if (!code) return NYBLER_ERROR_OUT_OF_MEMORY;
    *out_code = code;
    *out_code_size = text.size();
    return NYBLER_OK;
  }

  SetError(out_error, "unsupported WGSL output format");
  return NYBLER_ERROR_UNSUPPORTED;
}

NyblerResult CopySpirv(
  const void *source,
  size_t source_size,
  uint8_t **out_code,
  size_t *out_code_size,
  char **out_error
) {
  static const unsigned char kSpirvMagic[4] = {0x03, 0x02, 0x23, 0x07};

  if (source_size < 16 || source_size % 4 != 0 ||
      memcmp(source, kSpirvMagic, sizeof(kSpirvMagic)) != 0) {
    SetError(out_error, "input is not a SPIR-V module");
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  NyblerResult validation = ValidateSpirv(source, source_size, out_error);
  if (validation != NYBLER_OK) return validation;

  uint8_t *code = CopyBytes(source, source_size);
  if (!code) return NYBLER_ERROR_OUT_OF_MEMORY;
  *out_code = code;
  *out_code_size = source_size;
  return NYBLER_OK;
}

}  // namespace

extern "C" NyblerResult nybler_tint_translate_glsl(
  const void *source,
  size_t source_size,
  const char *entry_point,
  NyblerGlslStage stage,
  const NyblerGlslBinding *bindings,
  size_t binding_count,
  uint8_t **out_code,
  size_t *out_code_size,
  char **out_error
) {
  if (!out_code || !out_code_size || !source || source_size == 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_code = nullptr;
  *out_code_size = 0;
  if (out_error) *out_error = nullptr;
  try {
    return TranslateGlsl(
      source, source_size, entry_point, stage, bindings, binding_count,
      out_code, out_code_size, out_error);
  } catch (const std::bad_alloc &) {
    SetError(out_error, "out of memory while generating GLSL");
    return NYBLER_ERROR_OUT_OF_MEMORY;
  } catch (...) {
    SetError(out_error, "Tint GLSL generation failed");
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
}

extern "C" NyblerResult nybler_tint_translate_msl(
  const void *source,
  size_t source_size,
  const char *entry_point,
  const NyblerShaderBinding *bindings,
  size_t binding_count,
  uint8_t **out_code,
  size_t *out_code_size,
  char **out_error
) {
  if (!out_code || !out_code_size || !source || source_size == 0) {
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
  *out_code = nullptr;
  *out_code_size = 0;
  if (out_error) *out_error = nullptr;
  try {
    return TranslateMsl(
      source, source_size, entry_point, bindings, binding_count,
      out_code, out_code_size, out_error);
  } catch (const std::bad_alloc &) {
    SetError(out_error, "out of memory while generating MSL");
    return NYBLER_ERROR_OUT_OF_MEMORY;
  } catch (...) {
    SetError(out_error, "Tint MSL generation failed");
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
}

extern "C" NyblerResult nybler_spirv_validate(
  const void *code,
  size_t code_size,
  char **out_error
) {
  if (out_error) *out_error = nullptr;
  try {
    return ValidateSpirv(code, code_size, out_error);
  } catch (...) {
    SetError(out_error, "SPIR-V validation failed");
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
}

extern "C" NyblerResult nybler_tint_compile(
  NyblerShaderFormat source_format,
  const void *source,
  size_t source_size,
  NyblerShaderFormat target_format,
  uint8_t **out_code,
  size_t *out_code_size,
  char **out_error
) {
  if (!out_code || !out_code_size) return NYBLER_ERROR_INVALID_ARGUMENT;
  *out_code = nullptr;
  *out_code_size = 0;
  if (out_error) *out_error = nullptr;
  if (!source || source_size == 0) {
    SetError(out_error, "empty shader source");
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }

  try {
    if (source_format == NYBLER_SHADER_FORMAT_WGSL) {
      return CompileWgsl(source, source_size, target_format, out_code, out_code_size, out_error);
    }
    if (source_format == NYBLER_SHADER_FORMAT_SPIRV &&
        target_format == NYBLER_SHADER_FORMAT_SPIRV) {
      return CopySpirv(source, source_size, out_code, out_code_size, out_error);
    }
    if (source_format == target_format &&
        target_format != NYBLER_SHADER_FORMAT_UNKNOWN) {
      uint8_t *code = CopyBytes(source, source_size);
      if (!code) return NYBLER_ERROR_OUT_OF_MEMORY;
      *out_code = code;
      *out_code_size = source_size;
      return NYBLER_OK;
    }
    SetError(out_error, "unsupported shader conversion");
    return NYBLER_ERROR_UNSUPPORTED;
  } catch (const std::bad_alloc &) {
    SetError(out_error, "out of memory while compiling shader");
    return NYBLER_ERROR_OUT_OF_MEMORY;
  } catch (...) {
    SetError(out_error, "Tint shader compilation failed");
    return NYBLER_ERROR_INVALID_ARGUMENT;
  }
}
