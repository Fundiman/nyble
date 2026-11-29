#ifndef NYBLER_NYBLER_HPP
#define NYBLER_NYBLER_HPP

#include "nybler/nybler.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace nybler {

/* NybleR value names for the plain C ABI structs. They take the Skia-shaped
 * role but use Ny prefixes rather than copying Skia's names. The C ABI is
 * unchanged; these are just the vocabulary used by the C++ wrapper. */
using NyColor = NyblerColor;
using NyRect = NyblerRect;
using NyViewport = NyblerViewport;
using NyExtent3D = NyblerExtent3D;
using NyOrigin3D = NyblerOrigin3D;
using NyPictureItem = NyblerDisplayItem;
using NyEvent = NyblerEvent;
using NyFrameInfo = NyblerFrameInfo;
using NyFrameLoopOptions = NyblerFrameLoopOptions;
using NySurfaceDescriptorEx = NyblerSurfaceDescriptorEx;
using NyTextureViewDescriptor = NyblerTextureViewDescriptor;
using NyTextureDescriptorEx = NyblerTextureDescriptorEx;
using NyBindGroupEntryEx = NyblerBindGroupEntryEx;
using NyBindGroupDescriptorEx = NyblerBindGroupDescriptorEx;
using NyStencilFaceState = NyblerStencilFaceState;
using NyDepthStencilState = NyblerDepthStencilState;
using NyRenderPassColorAttachmentEx = NyblerRenderPassColorAttachmentEx;
using NyRenderPassDepthStencilAttachment = NyblerRenderPassDepthStencilAttachment;
using NyRenderPassDescriptorEx = NyblerRenderPassDescriptorEx;
using NyRenderPipelineDescriptorEx = NyblerRenderPipelineDescriptorEx;
using NyPipelineCacheDescriptor = NyblerPipelineCacheDescriptor;
using NyDescriptorPoolDescriptor = NyblerDescriptorPoolDescriptor;
using NyQuerySetDescriptor = NyblerQuerySetDescriptor;
using NyTextRendererDescriptorEx = NyblerTextRendererDescriptorEx;
using NyTextRendererStats = NyblerTextRendererStats;
using NyVertexArenaStats = NyblerVertexArenaStats;
using NyShaderReloadDescriptor = NyblerShaderReloadDescriptor;
using NyDebugOverlayDescriptor = NyblerDebugOverlayDescriptor;
using NyFrameCaptureDescriptor = NyblerFrameCaptureDescriptor;
using NyFrameReplayDescriptor = NyblerFrameReplayDescriptor;

/* A minimal paint description. It carries the color slot without adding a new
 * rendering path: callers pass it where a NyblerColor is expected. */
struct NyPaint {
  NyColor color;
};

enum class Backend : std::uint32_t {
  Auto = NYBLER_BACKEND_AUTO,
  MesaVulkan = NYBLER_BACKEND_MESA_VULKAN,
  MesaGL = NYBLER_BACKEND_MESA_GL,
  Null = NYBLER_BACKEND_NULL,
  Metal = NYBLER_BACKEND_METAL,
  Vulkan = NYBLER_BACKEND_VULKAN,
  Software = NYBLER_BACKEND_SOFTWARE,
};

enum class ShaderFormat : std::uint32_t {
  Unknown = NYBLER_SHADER_FORMAT_UNKNOWN,
  WGSL = NYBLER_SHADER_FORMAT_WGSL,
  SPIRV = NYBLER_SHADER_FORMAT_SPIRV,
  GLSL = NYBLER_SHADER_FORMAT_GLSL,
  MSL = NYBLER_SHADER_FORMAT_MSL,
  HLSL = NYBLER_SHADER_FORMAT_HLSL,
};

/* Typed bit masks for the C ABI's *USAGE and SHADER_STAGE fields. Use flags()
 * to combine them into the uint32_t bit field expected by descriptors. */
enum class BufferUsage : std::uint32_t {
  MapRead = NYBLER_BUFFER_USAGE_MAP_READ,
  MapWrite = NYBLER_BUFFER_USAGE_MAP_WRITE,
  CopySrc = NYBLER_BUFFER_USAGE_COPY_SRC,
  CopyDst = NYBLER_BUFFER_USAGE_COPY_DST,
  Index = NYBLER_BUFFER_USAGE_INDEX,
  Vertex = NYBLER_BUFFER_USAGE_VERTEX,
  Uniform = NYBLER_BUFFER_USAGE_UNIFORM,
  Storage = NYBLER_BUFFER_USAGE_STORAGE,
  Indirect = NYBLER_BUFFER_USAGE_INDIRECT,
  QueryResolve = NYBLER_BUFFER_USAGE_QUERY_RESOLVE,
};

enum class TextureUsage : std::uint32_t {
  CopySrc = NYBLER_TEXTURE_USAGE_COPY_SRC,
  CopyDst = NYBLER_TEXTURE_USAGE_COPY_DST,
  TextureBinding = NYBLER_TEXTURE_USAGE_TEXTURE_BINDING,
  StorageBinding = NYBLER_TEXTURE_USAGE_STORAGE_BINDING,
  RenderAttachment = NYBLER_TEXTURE_USAGE_RENDER_ATTACHMENT,
};

enum class ShaderStage : std::uint32_t {
  Vertex = NYBLER_SHADER_STAGE_VERTEX,
  Fragment = NYBLER_SHADER_STAGE_FRAGMENT,
  Compute = NYBLER_SHADER_STAGE_COMPUTE,
};

enum class QueryType : std::uint32_t {
  Timestamp = NYBLER_QUERY_TYPE_TIMESTAMP,
};

enum class Capability : std::uint32_t {
  TextureViews = NYBLER_CAPABILITY_TEXTURE_VIEWS,
  MipmapGeneration = NYBLER_CAPABILITY_MIPMAP_GENERATION,
  MSAA = NYBLER_CAPABILITY_MSAA,
  DepthStencil = NYBLER_CAPABILITY_DEPTH_STENCIL,
  TextureArrays = NYBLER_CAPABILITY_TEXTURE_ARRAYS,
  ComparisonSamplers = NYBLER_CAPABILITY_COMPARISON_SAMPLERS,
  PipelineCache = NYBLER_CAPABILITY_PIPELINE_CACHE,
  DescriptorPooling = NYBLER_CAPABILITY_DESCRIPTOR_POOLING,
  PresentModeSelection = NYBLER_CAPABILITY_PRESENT_MODE_SELECTION,
  TimestampQueries = NYBLER_CAPABILITY_TIMESTAMP_QUERIES,
};

enum class TextureViewDimension : std::uint32_t {
  D2 = NYBLER_TEXTURE_VIEW_DIMENSION_2D,
  D2Array = NYBLER_TEXTURE_VIEW_DIMENSION_2D_ARRAY,
  Depth2D = NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D,
  Depth2DArray = NYBLER_TEXTURE_VIEW_DIMENSION_DEPTH_2D_ARRAY,
};

enum class EventType : std::uint32_t {
  None = NYBLER_EVENT_NONE,
  Close = NYBLER_EVENT_CLOSE,
  Resize = NYBLER_EVENT_RESIZE,
  Focus = NYBLER_EVENT_FOCUS,
  Blur = NYBLER_EVENT_BLUR,
  KeyDown = NYBLER_EVENT_KEY_DOWN,
  KeyUp = NYBLER_EVENT_KEY_UP,
  Char = NYBLER_EVENT_CHAR,
  PointerDown = NYBLER_EVENT_POINTER_DOWN,
  PointerUp = NYBLER_EVENT_POINTER_UP,
  PointerMove = NYBLER_EVENT_POINTER_MOVE,
  PointerEnter = NYBLER_EVENT_POINTER_ENTER,
  PointerLeave = NYBLER_EVENT_POINTER_LEAVE,
  Scroll = NYBLER_EVENT_SCROLL,
};

enum class Action : std::uint32_t {
  Unknown = NYBLER_ACTION_UNKNOWN,
  Press = NYBLER_ACTION_PRESS,
  Release = NYBLER_ACTION_RELEASE,
  Repeat = NYBLER_ACTION_REPEAT,
};

enum class Modifier : std::uint32_t {
  Shift = NYBLER_MODIFIER_SHIFT,
  Control = NYBLER_MODIFIER_CONTROL,
  Alt = NYBLER_MODIFIER_ALT,
  Meta = NYBLER_MODIFIER_META,
  CapsLock = NYBLER_MODIFIER_CAPS_LOCK,
  NumLock = NYBLER_MODIFIER_NUM_LOCK,
};

enum class MouseButton : std::int32_t {
  None = NYBLER_MOUSE_BUTTON_NONE,
  Left = NYBLER_MOUSE_BUTTON_LEFT,
  Middle = NYBLER_MOUSE_BUTTON_MIDDLE,
  Right = NYBLER_MOUSE_BUTTON_RIGHT,
  X1 = NYBLER_MOUSE_BUTTON_X1,
  X2 = NYBLER_MOUSE_BUTTON_X2,
};

enum class Key : std::int32_t {
  Unknown = NYBLER_KEY_UNKNOWN,
  Backspace = NYBLER_KEY_BACKSPACE,
  Tab = NYBLER_KEY_TAB,
  Enter = NYBLER_KEY_ENTER,
  Shift = NYBLER_KEY_SHIFT,
  Control = NYBLER_KEY_CONTROL,
  Alt = NYBLER_KEY_ALT,
  Escape = NYBLER_KEY_ESCAPE,
  Space = NYBLER_KEY_SPACE,
  Left = NYBLER_KEY_LEFT,
  Up = NYBLER_KEY_UP,
  Right = NYBLER_KEY_RIGHT,
  Down = NYBLER_KEY_DOWN,
  Home = NYBLER_KEY_HOME,
  End = NYBLER_KEY_END,
  Insert = NYBLER_KEY_INSERT,
  Delete = NYBLER_KEY_DELETE,
  F1 = NYBLER_KEY_F1,
  F12 = NYBLER_KEY_F12,
};

enum class FrameAction : std::uint32_t {
  Continue = NYBLER_FRAME_CONTINUE,
  Stop = NYBLER_FRAME_STOP,
};

enum class FrameLoopFlag : std::uint32_t {
  None = NYBLER_FRAME_LOOP_FLAG_NONE,
  PollEvents = NYBLER_FRAME_LOOP_FLAG_POLL_EVENTS,
  Present = NYBLER_FRAME_LOOP_FLAG_PRESENT,
};

/* Present modes are single-bit values and the same type forms support masks. */
enum class PresentMode : std::uint32_t {
  Fifo = NYBLER_PRESENT_MODE_FIFO,
  FifoRelaxed = NYBLER_PRESENT_MODE_FIFO_RELAXED,
  Immediate = NYBLER_PRESENT_MODE_IMMEDIATE,
  Mailbox = NYBLER_PRESENT_MODE_MAILBOX,
};

enum class TextRendererFlag : std::uint32_t {
  None = NYBLER_TEXT_RENDERER_FLAG_NONE,
  IncludeAscii = NYBLER_TEXT_RENDERER_FLAG_INCLUDE_ASCII,
};

enum class ShaderReloadFlag : std::uint32_t {
  None = NYBLER_SHADER_RELOAD_FLAG_NONE,
  ValidateOnly = NYBLER_SHADER_RELOAD_FLAG_VALIDATE_ONLY,
};

enum class DebugOverlayFlag : std::uint32_t {
  None = NYBLER_DEBUG_OVERLAY_FLAG_NONE,
  Frame = NYBLER_DEBUG_OVERLAY_FLAG_FRAME,
  Arena = NYBLER_DEBUG_OVERLAY_FLAG_ARENA,
  Text = NYBLER_DEBUG_OVERLAY_FLAG_TEXT,
  Shader = NYBLER_DEBUG_OVERLAY_FLAG_SHADER,
};

/* Small flag operators keep callers from sprinkling static_cast across event
 * modifiers, frame-loop options, and descriptor usage fields. They are enabled
 * only for the flag enums declared above via a trait, so no preprocessing macro
 * leaks into consumer scope. */
namespace detail {

template <typename T>
struct is_flag_enum : std::false_type {};
template <>
struct is_flag_enum<Modifier> : std::true_type {};
template <>
struct is_flag_enum<BufferUsage> : std::true_type {};
template <>
struct is_flag_enum<TextureUsage> : std::true_type {};
template <>
struct is_flag_enum<ShaderStage> : std::true_type {};
template <>
struct is_flag_enum<Capability> : std::true_type {};
template <>
struct is_flag_enum<FrameLoopFlag> : std::true_type {};
template <>
struct is_flag_enum<PresentMode> : std::true_type {};
template <>
struct is_flag_enum<TextRendererFlag> : std::true_type {};
template <>
struct is_flag_enum<ShaderReloadFlag> : std::true_type {};
template <>
struct is_flag_enum<DebugOverlayFlag> : std::true_type {};

template <typename T>
inline constexpr bool is_flag_enum_v = is_flag_enum<T>::value;

}  // namespace detail

template <typename Flag, std::enable_if_t<detail::is_flag_enum_v<Flag>, int> = 0>
constexpr Flag operator|(Flag left, Flag right) noexcept {
  using U = std::underlying_type_t<Flag>;
  return static_cast<Flag>(static_cast<U>(left) | static_cast<U>(right));
}

template <typename Flag, std::enable_if_t<detail::is_flag_enum_v<Flag>, int> = 0>
constexpr Flag operator&(Flag left, Flag right) noexcept {
  using U = std::underlying_type_t<Flag>;
  return static_cast<Flag>(static_cast<U>(left) & static_cast<U>(right));
}

template <typename Flag, std::enable_if_t<detail::is_flag_enum_v<Flag>, int> = 0>
constexpr Flag operator^(Flag left, Flag right) noexcept {
  using U = std::underlying_type_t<Flag>;
  return static_cast<Flag>(static_cast<U>(left) ^ static_cast<U>(right));
}

template <typename Flag, std::enable_if_t<detail::is_flag_enum_v<Flag>, int> = 0>
constexpr Flag operator~(Flag value) noexcept {
  using U = std::underlying_type_t<Flag>;
  return static_cast<Flag>(~static_cast<U>(value));
}

template <typename Flag, std::enable_if_t<detail::is_flag_enum_v<Flag>, int> = 0>
constexpr Flag &operator|=(Flag &left, Flag right) noexcept {
  return left = left | right;
}

template <typename Flag, std::enable_if_t<detail::is_flag_enum_v<Flag>, int> = 0>
constexpr Flag &operator&=(Flag &left, Flag right) noexcept {
  return left = left & right;
}

template <typename Flag, std::enable_if_t<detail::is_flag_enum_v<Flag>, int> = 0>
constexpr Flag &operator^=(Flag &left, Flag right) noexcept {
  return left = left ^ right;
}

template <typename Flag>
constexpr std::underlying_type_t<Flag> flags(Flag value) noexcept {
  static_assert(detail::is_flag_enum_v<Flag>,
                "nybler::flags() requires a NybleR flag enum");
  return static_cast<std::underlying_type_t<Flag>>(value);
}

template <typename Flag, typename... Rest>
constexpr std::underlying_type_t<Flag> flags(Flag first, Rest... rest) noexcept {
  static_assert((std::is_same_v<Flag, Rest> && ...),
                "nybler::flags() cannot mix unrelated flag enums");
  return flags(first) | flags(rest...);
}

inline const char *result_string(NyblerResult result) noexcept {
  return nybler_result_string(result);
}

inline const char *backend_string(Backend backend) noexcept {
  return nybler_backend_string(static_cast<NyblerBackend>(backend));
}

struct Version {
  std::uint32_t number;
  std::string text;
};

inline Version version() {
  return {nybler_version_number(), nybler_version_string()};
}

namespace detail {

/* Owned handles mirror the C ABI's release function. The stable ABI stays C;
 * these wrappers only provide RAII and typed convenience methods. */
template <typename T, void (*Release)(T *)>
class OwnedHandle {
 public:
  OwnedHandle() = default;
  explicit OwnedHandle(T *handle) noexcept : handle_(handle) {}

  ~OwnedHandle() { reset(); }

  OwnedHandle(const OwnedHandle &) = delete;
  OwnedHandle &operator=(const OwnedHandle &) = delete;

  OwnedHandle(OwnedHandle &&other) noexcept : handle_(other.handle_) {
    other.handle_ = nullptr;
  }

  OwnedHandle &operator=(OwnedHandle &&other) noexcept {
    if (this != &other) {
      reset(other.handle_);
      other.handle_ = nullptr;
    }
    return *this;
  }

  [[nodiscard]] T *native_handle() const noexcept { return handle_; }
  [[nodiscard]] bool valid() const noexcept { return handle_ != nullptr; }

  void reset(T *handle = nullptr) noexcept {
    if (handle_ == handle) return;
    if (handle_) Release(handle_);
    handle_ = handle;
  }

  /* Relinquish ownership. Needed for C calls such as nybler_queue_submit()
   * that consume the underlying handle. */
  T *release() noexcept {
    T *handle = handle_;
    handle_ = nullptr;
    return handle;
  }

 protected:
  T *handle_ = nullptr;
};

/* Queues and render pass encoders are borrowed handles. They are movable but
 * never release the underlying object. */
template <typename T>
class BorrowedHandle {
 public:
  BorrowedHandle() = default;
  explicit BorrowedHandle(T *handle) noexcept : handle_(handle) {}
  ~BorrowedHandle() = default;

  BorrowedHandle(const BorrowedHandle &) = delete;
  BorrowedHandle &operator=(const BorrowedHandle &) = delete;

  BorrowedHandle(BorrowedHandle &&other) noexcept : handle_(other.handle_) {
    other.handle_ = nullptr;
  }

  BorrowedHandle &operator=(BorrowedHandle &&other) noexcept {
    if (this != &other) {
      handle_ = other.handle_;
      other.handle_ = nullptr;
    }
    return *this;
  }

  [[nodiscard]] T *native_handle() const noexcept { return handle_; }
  [[nodiscard]] bool valid() const noexcept { return handle_ != nullptr; }

  void reset(T *handle = nullptr) noexcept { handle_ = handle; }

 protected:
  T *handle_ = nullptr;
};

}  // namespace detail

class Instance {
 public:
  Instance() = default;
  Instance(const Instance &) = delete;
  Instance &operator=(const Instance &) = delete;

  explicit Instance(NyblerInstance *handle) : handle_(handle) {}

  ~Instance() { reset(); }

  Instance(Instance &&other) noexcept : handle_(other.handle_) {
    other.handle_ = nullptr;
  }

  Instance &operator=(Instance &&other) noexcept {
    if (this != &other) {
      reset();
      handle_ = other.handle_;
      other.handle_ = nullptr;
    }
    return *this;
  }

  [[nodiscard]] NyblerInstance *native_handle() const { return handle_; }
  [[nodiscard]] bool valid() const { return handle_ != nullptr; }

  void reset() {
    if (handle_) {
      nybler_shutdown(handle_);
      handle_ = nullptr;
    }
  }

 private:
  NyblerInstance *handle_ = nullptr;
};

inline NyblerResult init(
  Backend backend,
  bool headless,
  const char *preferred_adapter,
  Instance *out_instance
) {
  if (!out_instance) return NYBLER_ERROR_INVALID_ARGUMENT;

  NyblerInitOptions options{};
  options.version = 1;
  options.backend = static_cast<NyblerBackend>(backend);
  options.headless = headless ? 1 : 0;
  options.preferred_adapter = preferred_adapter;

  NyblerInstance *raw = nullptr;
  const NyblerResult result = nybler_init(&options, &raw);
  if (result == NYBLER_OK) *out_instance = Instance(raw);
  return result;
}

/* GPU resources keep WebGPU names. They borrow their device; release them
 * before the device. */
class Buffer : public detail::OwnedHandle<NyblerBuffer, nybler_buffer_release> {
 public:
  using OwnedHandle::OwnedHandle;

  NyblerResult write(std::uint64_t offset, const void *data, std::size_t size) {
    return nybler_buffer_write(handle_, offset, data, size);
  }

  NyblerResult read(std::uint64_t offset, void *data, std::size_t size) const {
    return nybler_buffer_read(handle_, offset, data, size);
  }

  template <typename T>
  NyblerResult write(std::uint64_t offset, const T &value) {
    static_assert(
      std::is_trivially_copyable<T>::value,
      "nybler::Buffer::write() requires a trivially copyable value");
    return write(offset, &value, sizeof(value));
  }

  template <typename T>
  NyblerResult read(std::uint64_t offset, T &value) const {
    static_assert(
      std::is_trivially_copyable<T>::value,
      "nybler::Buffer::read() requires a trivially copyable value");
    return read(offset, &value, sizeof(value));
  }

  NyblerResult write(std::uint64_t offset, const std::vector<std::uint8_t> &bytes) {
    return write(offset, bytes.data(), bytes.size());
  }

  NyblerResult read(
    std::uint64_t offset,
    std::size_t size,
    std::vector<std::uint8_t> &bytes
  ) const {
    bytes.resize(size);
    return read(offset, bytes.data(), size);
  }
};

class QuerySet
  : public detail::OwnedHandle<NyblerQuerySet, nybler_query_set_release> {
 public:
  using OwnedHandle::OwnedHandle;

  [[nodiscard]] std::uint32_t count() const noexcept {
    return nybler_query_set_get_count(handle_);
  }
};

class Texture : public detail::OwnedHandle<NyblerTexture, nybler_texture_release> {
 public:
  using OwnedHandle::OwnedHandle;
};

class TextureView
  : public detail::OwnedHandle<NyblerTextureView, nybler_texture_view_release> {
 public:
  using OwnedHandle::OwnedHandle;
};

class BindGroup : public detail::OwnedHandle<NyblerBindGroup, nybler_bind_group_release> {
 public:
  using OwnedHandle::OwnedHandle;
};

class PipelineCache
  : public detail::OwnedHandle<NyblerPipelineCache, nybler_pipeline_cache_release> {
  public:
   using OwnedHandle::OwnedHandle;

   NyblerResult get_data(std::vector<std::uint8_t> &out_data) const {
     std::uint8_t *raw = nullptr;
     std::size_t size = 0;
     const NyblerResult result = nybler_pipeline_cache_get_data(handle_, &raw, &size);
     if (result != NYBLER_OK) return result;
     if (raw && size) out_data.assign(raw, raw + size);
     else out_data.clear();
     nybler_pipeline_cache_data_release(raw);
     return NYBLER_OK;
   }

   [[nodiscard]] std::vector<std::uint8_t> data() const {
     std::vector<std::uint8_t> result;
     (void)get_data(result);
     return result;
   }
};

class DescriptorPool
  : public detail::OwnedHandle<NyblerDescriptorPool, nybler_descriptor_pool_release> {
  public:
   using OwnedHandle::OwnedHandle;

   NyblerResult create_bind_group(
     const NyblerBindGroupDescriptorEx &descriptor,
     BindGroup &out_group
   ) {
     NyblerBindGroup *raw = nullptr;
     const NyblerResult result =
       nybler_descriptor_pool_create_bind_group(handle_, &descriptor, &raw);
     if (result == NYBLER_OK) out_group.reset(raw);
     return result;
   }
};

class RenderPipeline
  : public detail::OwnedHandle<NyblerRenderPipeline, nybler_render_pipeline_release> {
  public:
   using OwnedHandle::OwnedHandle;
};

/* Shader modules keep WebGPU naming. Reload keeps the handle stable and
 * rebuilds dependent pipelines transactionally; callers must not reload while
 * commands are recording or in flight. */
class ShaderModule
  : public detail::OwnedHandle<NyblerShaderModule, nybler_shader_module_release> {
  public:
   using OwnedHandle::OwnedHandle;

   [[nodiscard]] std::uint32_t version() const noexcept {
     return nybler_shader_module_get_version(handle_);
   }

   NyblerResult reload(
     const NyShaderReloadDescriptor &descriptor,
     std::uint32_t *out_version = nullptr,
     std::string *out_error = nullptr
   ) {
     char *raw_error = nullptr;
     const NyblerResult result = nybler_shader_module_reload(
       handle_, &descriptor, out_version, out_error ? &raw_error : nullptr);
     if (out_error) {
       if (raw_error) *out_error = raw_error;
       else out_error->clear();
     }
     nybler_string_release(raw_error);
     return result;
   }
};

class Device : public detail::BorrowedHandle<NyblerDevice> {
 public:
  using BorrowedHandle::BorrowedHandle;

  [[nodiscard]] std::uint32_t capabilities() const noexcept {
    return nybler_device_get_capabilities(handle_);
  }

  [[nodiscard]] bool supports(Capability capability) const noexcept {
    return nybler_device_supports_capability(
      handle_, static_cast<NyblerCapability>(capability)) != 0;
  }

  NyblerResult timestamp_period(double &out_period) const {
    return nybler_device_get_timestamp_period(handle_, &out_period);
  }

  [[nodiscard]] double timestamp_period() const {
    double period = 0.0;
    (void)timestamp_period(period);
    return period;
  }

  NyblerResult create_query_set(
    const NyQuerySetDescriptor &descriptor,
    QuerySet &out_query_set
  ) {
    NyblerQuerySet *raw = nullptr;
    const NyblerResult result =
      nybler_device_create_query_set(handle_, &descriptor, &raw);
    if (result == NYBLER_OK) out_query_set.reset(raw);
    return result;
  }

  NyblerResult create_texture_ex(
    const NyblerTextureDescriptorEx &descriptor,
    Texture &out_texture
  ) {
    NyblerTexture *raw = nullptr;
    const NyblerResult result =
      nybler_device_create_texture_ex(handle_, &descriptor, &raw);
    if (result == NYBLER_OK) out_texture.reset(raw);
    return result;
  }

  NyblerResult create_texture_view(
    const NyblerTextureViewDescriptor &descriptor,
    TextureView &out_view
  ) {
    NyblerTextureView *raw = nullptr;
    const NyblerResult result =
      nybler_device_create_texture_view(handle_, &descriptor, &raw);
    if (result == NYBLER_OK) out_view.reset(raw);
    return result;
  }

  NyblerResult create_bind_group_ex(
    const NyblerBindGroupDescriptorEx &descriptor,
    BindGroup &out_group
  ) {
    NyblerBindGroup *raw = nullptr;
    const NyblerResult result =
      nybler_device_create_bind_group_ex(handle_, &descriptor, &raw);
    if (result == NYBLER_OK) out_group.reset(raw);
    return result;
  }

  NyblerResult create_pipeline_cache(
    const NyblerPipelineCacheDescriptor &descriptor,
    PipelineCache &out_cache
  ) {
    NyblerPipelineCache *raw = nullptr;
    const NyblerResult result =
      nybler_device_create_pipeline_cache(handle_, &descriptor, &raw);
    if (result == NYBLER_OK) out_cache.reset(raw);
    return result;
  }

  NyblerResult create_descriptor_pool(
    const NyblerDescriptorPoolDescriptor &descriptor,
    DescriptorPool &out_pool
  ) {
    NyblerDescriptorPool *raw = nullptr;
    const NyblerResult result =
      nybler_device_create_descriptor_pool(handle_, &descriptor, &raw);
    if (result == NYBLER_OK) out_pool.reset(raw);
    return result;
  }

  NyblerResult create_render_pipeline_ex(
    const NyblerRenderPipelineDescriptorEx &descriptor,
    RenderPipeline &out_pipeline
  ) {
    NyblerRenderPipeline *raw = nullptr;
    const NyblerResult result =
      nybler_device_create_render_pipeline_ex(handle_, &descriptor, &raw);
    if (result == NYBLER_OK) out_pipeline.reset(raw);
    return result;
  }
};

class ComputePipeline
  : public detail::OwnedHandle<NyblerComputePipeline, nybler_compute_pipeline_release> {
 public:
  using OwnedHandle::OwnedHandle;
};

/* A windowed surface borrows its device. The texture returned by
 * current_texture() is also borrowed: the surface owns and replaces it. */
class Surface : public detail::OwnedHandle<NyblerSurface, nybler_surface_release> {
 public:
  using OwnedHandle::OwnedHandle;

  [[nodiscard]] Backend backend() const noexcept {
    return static_cast<Backend>(nybler_surface_backend(handle_));
  }

  [[nodiscard]] NyblerTexture *current_texture() const noexcept {
    return nybler_surface_current_texture(handle_);
  }

  NyblerResult present() { return nybler_surface_present(handle_); }
  void poll_events() { nybler_surface_poll_events(handle_); }

  NyblerResult set_present_mode(PresentMode mode) {
    return nybler_surface_set_present_mode(
      handle_, static_cast<NyblerPresentMode>(mode));
  }

  [[nodiscard]] PresentMode present_mode() const noexcept {
    return static_cast<PresentMode>(nybler_surface_get_present_mode(handle_));
  }

  [[nodiscard]] std::uint32_t supported_present_modes() const noexcept {
    return nybler_surface_get_supported_present_modes(handle_);
  }

  [[nodiscard]] bool supports_present_mode(PresentMode mode) const noexcept {
    return (supported_present_modes() & flags(mode)) != 0;
  }
  [[nodiscard]] bool should_close() const noexcept {
    return nybler_surface_should_close(handle_) != 0;
  }

  NyblerResult add_dirty_rect(const NyRect &rect) {
    return nybler_surface_add_dirty_rect(handle_, &rect);
  }

  void clear_dirty_rects() noexcept { nybler_surface_clear_dirty_rects(handle_); }

  [[nodiscard]] std::size_t dirty_rect_count() const noexcept {
    return nybler_surface_dirty_rect_count(handle_);
  }

  NyblerResult get_dirty_rect(std::size_t index, NyRect &out_rect) const {
    return nybler_surface_get_dirty_rect(handle_, index, &out_rect);
  }

  NyblerResult get_size(std::uint32_t &width, std::uint32_t &height) const {
    return nybler_surface_get_size(handle_, &width, &height);
  }

  using EventCallback = NyblerEventCallback;
  using FrameCallback = NyblerFrameCallback;

  void set_event_callback(EventCallback callback, void *userdata = nullptr) noexcept {
    nybler_surface_set_event_callback(handle_, callback, userdata);
  }

  void bind_event_document(
    NyblerDocument *document,
    NyblerLayout *layout = nullptr
  ) noexcept {
    nybler_surface_bind_event_document(handle_, document, layout);
  }

  void set_should_close(bool value = true) noexcept {
    nybler_surface_set_should_close(handle_, value ? 1 : 0);
  }

  NyblerResult run_loop(
    const NyFrameLoopOptions &options,
    FrameCallback callback,
    void *userdata = nullptr
  ) {
    return nybler_surface_run_loop(handle_, &options, callback, userdata);
  }

  NyblerResult run_loop(FrameCallback callback, void *userdata = nullptr) {
    return nybler_surface_run_loop(handle_, nullptr, callback, userdata);
  }
};

class CommandBuffer
  : public detail::OwnedHandle<NyblerCommandBuffer, nybler_command_buffer_release> {
 public:
  using OwnedHandle::OwnedHandle;
};

class RenderPassEncoder : public detail::BorrowedHandle<NyblerRenderPassEncoder> {
 public:
  using BorrowedHandle::BorrowedHandle;

  RenderPassEncoder(RenderPassEncoder &&other) noexcept
    : BorrowedHandle(std::move(other)) {}

  RenderPassEncoder &operator=(RenderPassEncoder &&other) noexcept {
    if (this != &other) {
      end();
      BorrowedHandle::operator=(std::move(other));
    }
    return *this;
  }

  ~RenderPassEncoder() { end(); }

  void end() {
    if (!handle_) return;
    nybler_render_pass_end(handle_);
    handle_ = nullptr;
  }

  void set_pipeline(NyblerRenderPipeline *pipeline) {
    nybler_render_pass_set_pipeline(handle_, pipeline);
  }

  void set_pipeline(const RenderPipeline &pipeline) {
    set_pipeline(pipeline.native_handle());
  }

  void set_bind_group(std::uint32_t index, NyblerBindGroup *group) {
    nybler_render_pass_set_bind_group(handle_, index, group);
  }

  void set_bind_group(std::uint32_t index, const BindGroup &group) {
    set_bind_group(index, group.native_handle());
  }

  void set_vertex_buffer(std::uint32_t slot, const Buffer &buffer, std::uint64_t offset = 0) {
    nybler_render_pass_set_vertex_buffer(handle_, slot, buffer.native_handle(), offset);
  }

  void draw(
    std::uint32_t vertex_count,
    std::uint32_t instance_count = 1,
    std::uint32_t first_vertex = 0,
    std::uint32_t first_instance = 0
  ) {
    nybler_render_pass_draw(
      handle_, vertex_count, instance_count, first_vertex, first_instance);
  }
};

class ComputePassEncoder : public detail::BorrowedHandle<NyblerComputePassEncoder> {
 public:
  using BorrowedHandle::BorrowedHandle;

  ComputePassEncoder(ComputePassEncoder &&other) noexcept
    : BorrowedHandle(std::move(other)) {}

  ComputePassEncoder &operator=(ComputePassEncoder &&other) noexcept {
    if (this != &other) {
      end();
      BorrowedHandle::operator=(std::move(other));
    }
    return *this;
  }

  ~ComputePassEncoder() { end(); }

  void set_pipeline(NyblerComputePipeline *pipeline) {
    nybler_compute_pass_set_pipeline(handle_, pipeline);
  }

  void set_pipeline(const ComputePipeline &pipeline) {
    set_pipeline(pipeline.native_handle());
  }

  void set_pipeline(const ComputePipeline *pipeline) {
    set_pipeline(pipeline ? pipeline->native_handle() : nullptr);
  }

  void set_bind_group(std::uint32_t index, NyblerBindGroup *group) {
    nybler_compute_pass_set_bind_group(handle_, index, group);
  }

  void dispatch(
    std::uint32_t workgroup_count_x,
    std::uint32_t workgroup_count_y = 1,
    std::uint32_t workgroup_count_z = 1
  ) {
    nybler_compute_pass_dispatch(
      handle_, workgroup_count_x, workgroup_count_y, workgroup_count_z);
  }

  void end() {
    if (!handle_) return;
    nybler_compute_pass_end(handle_);
    handle_ = nullptr;
  }
};

class CommandEncoder
  : public detail::OwnedHandle<NyblerCommandEncoder, nybler_command_encoder_release> {
 public:
  using OwnedHandle::OwnedHandle;

  NyblerResult begin_render_pass(
    const NyblerRenderPassDescriptor &descriptor,
    RenderPassEncoder &out_pass
  ) {
    NyblerRenderPassEncoder *raw = nullptr;
    const NyblerResult result =
      nybler_command_encoder_begin_render_pass(handle_, &descriptor, &raw);
    if (result == NYBLER_OK) out_pass.reset(raw);
    return result;
  }

  NyblerResult begin_render_pass_ex(
    const NyblerRenderPassDescriptorEx &descriptor,
    RenderPassEncoder &out_pass
  ) {
    NyblerRenderPassEncoder *raw = nullptr;
    const NyblerResult result =
      nybler_command_encoder_begin_render_pass_ex(handle_, &descriptor, &raw);
    if (result == NYBLER_OK) out_pass.reset(raw);
    return result;
  }

  NyblerResult begin_compute_pass(
    const NyblerComputePassDescriptor &descriptor,
    ComputePassEncoder &out_pass
  ) {
    NyblerComputePassEncoder *raw = nullptr;
    const NyblerResult result =
      nybler_command_encoder_begin_compute_pass(handle_, &descriptor, &raw);
    if (result == NYBLER_OK) out_pass.reset(raw);
    return result;
  }

  NyblerResult begin_compute_pass(ComputePassEncoder &out_pass) {
    NyblerComputePassDescriptor descriptor{};
    return begin_compute_pass(descriptor, out_pass);
  }

  NyblerResult copy_buffer_to_buffer(const NyblerBufferCopyDescriptor &copy) {
    return nybler_command_encoder_copy_buffer_to_buffer(handle_, &copy);
  }

  NyblerResult copy_buffer_to_buffer(
    const Buffer &source,
    std::uint64_t source_offset,
    const Buffer &destination,
    std::uint64_t destination_offset,
    std::uint64_t size
  ) {
    NyblerBufferCopyDescriptor copy{};
    copy.source = source.native_handle();
    copy.source_offset = source_offset;
    copy.destination = destination.native_handle();
    copy.destination_offset = destination_offset;
    copy.size = size;
    return copy_buffer_to_buffer(copy);
  }

  NyblerResult copy_texture_to_buffer(
    const NyblerImageCopyTexture &source,
    const NyblerImageCopyBuffer &destination,
    const NyblerExtent3D &copy_size
  ) {
    return nybler_command_encoder_copy_texture_to_buffer(
      handle_, &source, &destination, &copy_size);
  }

  NyblerResult copy_texture_to_buffer(
    const Texture &texture,
    const Buffer &buffer,
    const NyblerExtent3D &copy_size,
    std::uint32_t bytes_per_row,
    std::uint64_t destination_offset = 0,
    const NyblerOrigin3D &origin = NyblerOrigin3D(),
    std::uint32_t mip_level = 0,
    std::uint32_t rows_per_image = 0
  ) {
    NyblerImageCopyTexture source{};
    source.texture = texture.native_handle();
    source.mip_level = mip_level;
    source.origin = origin;

    NyblerImageCopyBuffer destination{};
    destination.buffer = buffer.native_handle();
    destination.offset = destination_offset;
    destination.bytes_per_row = bytes_per_row;
    destination.rows_per_image = rows_per_image;

    return copy_texture_to_buffer(source, destination, copy_size);
  }

  NyblerResult generate_mipmaps(NyblerTexture *texture) {
    return nybler_command_encoder_generate_mipmaps(handle_, texture);
  }

  NyblerResult generate_mipmaps(const Texture &texture) {
    return generate_mipmaps(texture.native_handle());
  }

  NyblerResult write_timestamp(NyblerQuerySet *query_set, std::uint32_t index) {
    return nybler_command_encoder_write_timestamp(handle_, query_set, index);
  }

  NyblerResult write_timestamp(const QuerySet &query_set, std::uint32_t index) {
    return write_timestamp(query_set.native_handle(), index);
  }

  NyblerResult resolve_query_set(
    NyblerQuerySet *query_set,
    std::uint32_t first_query,
    std::uint32_t count,
    NyblerBuffer *destination,
    std::uint64_t destination_offset
  ) {
    return nybler_command_encoder_resolve_query_set(
      handle_, query_set, first_query, count, destination, destination_offset);
  }

  NyblerResult resolve_query_set(
    const QuerySet &query_set,
    std::uint32_t first_query,
    std::uint32_t count,
    const Buffer &destination,
    std::uint64_t destination_offset
  ) {
    return resolve_query_set(
      query_set.native_handle(), first_query, count,
      destination.native_handle(), destination_offset);
  }

  NyblerResult finish(CommandBuffer &out_commands) {
    NyblerCommandBuffer *raw = nullptr;
    const NyblerResult result = nybler_command_encoder_finish(handle_, &raw);
    if (result == NYBLER_OK) out_commands.reset(raw);
    return result;
  }
};

class Queue : public detail::BorrowedHandle<NyblerQueue> {
 public:
  using BorrowedHandle::BorrowedHandle;

  NyblerResult submit(CommandBuffer &commands) {
    NyblerCommandBuffer *raw = commands.native_handle();
    const NyblerResult result = nybler_queue_submit(handle_, 1, &raw);
    /* nybler_queue_submit() consumes command buffers on every accepted call.
     * Detach unconditionally so a backend failure cannot cause a double free. */
    commands.release();
    return result;
  }

  NyblerResult submit(std::initializer_list<CommandBuffer *> command_buffers) {
    std::vector<NyblerCommandBuffer *> raw;
    raw.reserve(command_buffers.size());
    for (CommandBuffer *commands : command_buffers) {
      raw.push_back(commands ? commands->native_handle() : nullptr);
    }

    const NyblerResult result =
      nybler_queue_submit(handle_, raw.size(), raw.data());
    for (CommandBuffer *commands : command_buffers) {
      if (commands) commands->release();
    }
    return result;
  }
};

/* NybleR painting objects. They still call the same nybler_painter_* and
 * nybler_text_renderer_* C entry points; only the C++ names change. */
class NyFont : public detail::OwnedHandle<NyblerTextRenderer, nybler_text_renderer_release> {
 public:
  using OwnedHandle::OwnedHandle;

  NyblerResult ensure_codepoints(const std::uint32_t *codepoints, std::size_t count) {
    return nybler_text_renderer_ensure_codepoints(handle_, codepoints, count);
  }

  NyblerResult ensure_codepoints(std::initializer_list<std::uint32_t> codepoints) {
    return ensure_codepoints(codepoints.begin(), codepoints.size());
  }

  NyblerResult ensure_glyphs(const char *utf8, std::size_t length) {
    return nybler_text_renderer_ensure_glyphs(handle_, utf8, length);
  }

  NyblerResult ensure_glyphs(const char *utf8) {
    return ensure_glyphs(utf8, std::strlen(utf8));
  }

  [[nodiscard]] NyblerTextRendererStats stats() const noexcept {
    NyblerTextRendererStats result{};
    nybler_text_renderer_get_stats(handle_, &result);
    return result;
  }
};

/* Optional retained vertex staging for NyCanvas. The underlying arena is
 * borrowed by the canvas, so keep it alive while commands are in use. */
class NyVertexArena
  : public detail::OwnedHandle<NyblerVertexArena, nybler_vertex_arena_release> {
 public:
  using OwnedHandle::OwnedHandle;

  [[nodiscard]] NyblerVertexArenaStats stats() const noexcept {
    NyblerVertexArenaStats result{};
    nybler_vertex_arena_get_stats(handle_, &result);
    return result;
  }
};

/* A display list is the retained drawing record. It borrows the layout that
 * produced it, so release the picture before that layout. */
class NyPicture : public detail::OwnedHandle<NyblerDisplayList, nybler_display_list_release> {
 public:
  using OwnedHandle::OwnedHandle;

  [[nodiscard]] std::size_t length() const noexcept {
    return nybler_display_list_length(handle_);
  }

  [[nodiscard]] const NyPictureItem *item(std::size_t index) const noexcept {
    return nybler_display_list_item(handle_, index);
  }

  NyblerResult append_rect(const NyRect &rect, const NyPaint &paint) {
    return nybler_display_list_append_rect(handle_, &rect, &paint.color);
  }

  NyblerResult append_text(
    const char *text,
    std::size_t text_length,
    const NyRect &rect,
    const NyPaint &paint
  ) {
    return nybler_display_list_append_text(
      handle_, &rect, &paint.color, text, text_length);
  }

  NyblerResult append_text(
    const char *text,
    const NyRect &rect,
    const NyPaint &paint
  ) {
    return append_text(text, std::strlen(text), rect, paint);
  }

  void clear() noexcept { nybler_display_list_clear(handle_); }

  NyblerResult reserve(std::size_t item_capacity) {
    return nybler_display_list_reserve(handle_, item_capacity);
  }

  NyblerResult layout_into(NyblerLayout *layout) {
    return nybler_layout_display_list_into(layout, handle_);
  }
};

inline NyblerResult create_picture(NyPicture *out_picture);

class NyCanvas : public detail::OwnedHandle<NyblerPainter, nybler_painter_release> {
 public:
  using OwnedHandle::OwnedHandle;

  /* nybler_painter_record() begins and ends its own render pass, so callers
   * finish and submit the encoder afterwards. */
  NyblerResult draw_picture(
    const NyPicture &picture,
    CommandEncoder &encoder,
    const NyViewport &viewport,
    const NyblerRenderPassDescriptor &render_pass
  ) {
    return nybler_painter_record(
      handle_, encoder.native_handle(), &viewport, picture.native_handle(), &render_pass);
  }

  NyblerResult draw_picture_dirty(
    const NyPicture &picture,
    CommandEncoder &encoder,
    const NyViewport &viewport,
    const NyblerRenderPassDescriptor &render_pass,
    const NyRect *dirty_rects,
    std::size_t dirty_rect_count
  ) {
    return nybler_painter_record_dirty(
      handle_, encoder.native_handle(), &viewport, picture.native_handle(),
      &render_pass, dirty_rects, dirty_rect_count);
  }

  NyblerResult draw_picture_dirty(
    const NyPicture &picture,
    CommandEncoder &encoder,
    const NyViewport &viewport,
    const NyblerRenderPassDescriptor &render_pass,
    const std::vector<NyRect> &dirty_rects
  ) {
    return draw_picture_dirty(
      picture, encoder, viewport, render_pass,
      dirty_rects.empty() ? nullptr : dirty_rects.data(), dirty_rects.size());
  }

  NyblerResult draw_rect(
    const NyRect &rect,
    const NyPaint &paint,
    CommandEncoder &encoder,
    const NyViewport &viewport,
    const NyblerRenderPassDescriptor &render_pass
  ) {
    NyPicture picture;
    NyblerResult result = create_picture(&picture);
    if (result != NYBLER_OK) return result;
    result = picture.append_rect(rect, paint);
    if (result != NYBLER_OK) return result;
    return draw_picture(picture, encoder, viewport, render_pass);
  }

  NyblerResult draw_text(
    const char *text,
    std::size_t text_length,
    const NyRect &rect,
    const NyPaint &paint,
    NyFont &font,
    CommandEncoder &encoder,
    const NyViewport &viewport,
    const NyblerRenderPassDescriptor &render_pass
  ) {
    NyPicture picture;
    NyblerResult result = create_picture(&picture);
    if (result != NYBLER_OK) return result;
    result = picture.append_text(text, text_length, rect, paint);
    if (result != NYBLER_OK) return result;
    set_font(font);
    return draw_picture(picture, encoder, viewport, render_pass);
  }

  NyblerResult draw_text(
    const char *text,
    const NyRect &rect,
    const NyPaint &paint,
    NyFont &font,
    CommandEncoder &encoder,
    const NyViewport &viewport,
    const NyblerRenderPassDescriptor &render_pass
  ) {
    return draw_text(
      text, std::strlen(text), rect, paint, font, encoder, viewport, render_pass);
  }

  void set_font(NyFont &font) {
    nybler_painter_set_text_renderer(handle_, font.native_handle());
  }

  void clear_font() {
    nybler_painter_set_text_renderer(handle_, nullptr);
  }

  void set_vertex_arena(NyVertexArena &arena) {
    nybler_painter_set_vertex_arena(handle_, arena.native_handle());
  }

  void clear_vertex_arena() {
    nybler_painter_set_vertex_arena(handle_, nullptr);
  }
};

/* Developer tools keep Ny-prefixed names: they are neither GPU resources nor
 * painting primitives. Overlay items are ordinary NyPicture display items. */
class NyDebugOverlay
  : public detail::OwnedHandle<NyblerDebugOverlay, nybler_debug_overlay_release> {
  public:
   using OwnedHandle::OwnedHandle;

   void set_frame_info(const NyFrameInfo &frame) {
     nybler_debug_overlay_set_frame_info(handle_, &frame);
   }

   void set_arena_stats(const NyVertexArenaStats &stats) {
     nybler_debug_overlay_set_arena_stats(handle_, &stats);
   }

   void set_text_stats(const NyTextRendererStats &stats) {
     nybler_debug_overlay_set_text_stats(handle_, &stats);
   }

   void set_shader_version(const char *label, std::uint32_t version) {
     nybler_debug_overlay_set_shader_version(handle_, label, version);
   }

   NyblerResult add_line(const char *text, std::size_t text_length) {
     return nybler_debug_overlay_add_line(handle_, text, text_length);
   }

   NyblerResult add_line(const std::string &text) {
     return add_line(text.data(), text.size());
   }

   void clear_lines() noexcept { nybler_debug_overlay_clear_lines(handle_); }

   NyblerResult build(NyPicture &list) const {
     return nybler_debug_overlay_build(handle_, list.native_handle());
   }

   NyblerResult record(
     NyCanvas &canvas,
     CommandEncoder &encoder,
     const NyViewport &viewport,
     const NyblerRenderPassDescriptor &render_pass
   ) {
     return nybler_debug_overlay_record(
       handle_, canvas.native_handle(), encoder.native_handle(),
       &viewport, &render_pass);
   }
};

class NyFrameCapture
  : public detail::OwnedHandle<NyblerFrameCapture, nybler_frame_capture_release> {
  public:
   using OwnedHandle::OwnedHandle;

   NyblerResult begin(
     const NyFrameInfo &frame,
     const NyViewport &viewport,
     const NyRect *dirty_rects,
     std::size_t dirty_rect_count
   ) {
     return nybler_frame_capture_begin(
       handle_, &frame, &viewport, dirty_rects, dirty_rect_count);
   }

   NyblerResult begin(
     const NyFrameInfo &frame,
     const NyViewport &viewport,
     const std::vector<NyRect> &dirty_rects
   ) {
     return begin(
       frame, viewport,
       dirty_rects.empty() ? nullptr : dirty_rects.data(), dirty_rects.size());
   }

   NyblerResult append_display_list(const NyPicture &list) {
     return nybler_frame_capture_append_display_list(
       handle_, list.native_handle());
   }

   NyblerResult end() { return nybler_frame_capture_end(handle_); }

   NyblerResult get_data(const std::uint8_t **out_data, std::size_t *out_size) {
     return nybler_frame_capture_get_data(handle_, out_data, out_size);
   }

   NyblerResult write_file(const char *path) {
     return nybler_frame_capture_write_file(handle_, path);
   }
};

class NyFrameReplay
  : public detail::OwnedHandle<NyblerFrameReplay, nybler_frame_replay_release> {
  public:
   using OwnedHandle::OwnedHandle;

   [[nodiscard]] std::size_t frame_count() const noexcept {
     return nybler_frame_replay_get_frame_count(handle_);
   }

   NyblerResult frame_info(std::size_t index, NyFrameInfo &out_frame) const {
     return nybler_frame_replay_get_frame_info(handle_, index, &out_frame);
   }

   NyblerResult viewport(std::size_t index, NyViewport &out_viewport) const {
     return nybler_frame_replay_get_viewport(handle_, index, &out_viewport);
   }

   NyblerResult display_list(std::size_t index, NyblerDisplayList **out_list) const {
     return nybler_frame_replay_get_display_list(handle_, index, out_list);
   }

   [[nodiscard]] std::size_t dirty_rect_count(std::size_t index) const noexcept {
     return nybler_frame_replay_get_dirty_rect_count(handle_, index);
   }

   [[nodiscard]] const NyRect *dirty_rect(
     std::size_t index,
     std::size_t rect_index
   ) const noexcept {
     return nybler_frame_replay_get_dirty_rect(handle_, index, rect_index);
   }

   NyblerResult record_frame(
     std::size_t index,
     NyCanvas &canvas,
     CommandEncoder &encoder,
     const NyblerRenderPassDescriptor &render_pass
   ) const {
     return nybler_frame_replay_record_frame(
       handle_, index, canvas.native_handle(), encoder.native_handle(),
       &render_pass);
   }
};

inline NyblerResult create_buffer(
  NyblerDevice *device,
  const NyblerBufferDescriptor &descriptor,
  Buffer *out_buffer
) {
  if (!out_buffer) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerBuffer *raw = nullptr;
  const NyblerResult result = nybler_device_create_buffer(device, &descriptor, &raw);
  if (result == NYBLER_OK) *out_buffer = Buffer(raw);
  return result;
}

inline NyblerResult create_query_set(
  NyblerDevice *device,
  const NyQuerySetDescriptor &descriptor,
  QuerySet *out_query_set
) {
  if (!out_query_set) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerQuerySet *raw = nullptr;
  const NyblerResult result =
    nybler_device_create_query_set(device, &descriptor, &raw);
  if (result == NYBLER_OK) *out_query_set = QuerySet(raw);
  return result;
}

inline NyblerResult create_shader_module(
  NyblerDevice *device,
  ShaderFormat format,
  const void *code,
  std::size_t code_size,
  const char *label,
  ShaderModule *out_module
) {
  if (!out_module) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerShaderModule *raw = nullptr;
  const NyblerResult result = nybler_shader_module_create(
    device, static_cast<NyblerShaderFormat>(format),
    code, code_size, label, &raw);
  if (result == NYBLER_OK) *out_module = ShaderModule(raw);
  return result;
}

inline NyblerResult create_debug_overlay(
  NyblerDevice *device,
  const NyDebugOverlayDescriptor &descriptor,
  NyDebugOverlay *out_overlay
) {
  if (!out_overlay) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerDebugOverlay *raw = nullptr;
  const NyblerResult result =
    nybler_debug_overlay_create(device, &descriptor, &raw);
  if (result == NYBLER_OK) *out_overlay = NyDebugOverlay(raw);
  return result;
}

inline NyblerResult create_frame_capture(
  NyblerDevice *device,
  const NyFrameCaptureDescriptor &descriptor,
  NyFrameCapture *out_capture
) {
  if (!out_capture) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerFrameCapture *raw = nullptr;
  const NyblerResult result =
    nybler_frame_capture_create(device, &descriptor, &raw);
  if (result == NYBLER_OK) *out_capture = NyFrameCapture(raw);
  return result;
}

inline NyblerResult create_frame_replay(
  NyblerDevice *device,
  const NyFrameReplayDescriptor &descriptor,
  const void *data,
  std::size_t data_size,
  NyFrameReplay *out_replay
) {
  if (!out_replay) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerFrameReplay *raw = nullptr;
  const NyblerResult result = nybler_frame_replay_create(
    device, &descriptor, data, data_size, &raw);
  if (result == NYBLER_OK) *out_replay = NyFrameReplay(raw);
  return result;
}

inline NyblerResult create_frame_replay_from_file(
  NyblerDevice *device,
  const NyFrameReplayDescriptor &descriptor,
  const char *path,
  NyFrameReplay *out_replay
) {
  if (!out_replay) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerFrameReplay *raw = nullptr;
  const NyblerResult result =
    nybler_frame_replay_create_from_file(device, &descriptor, path, &raw);
  if (result == NYBLER_OK) *out_replay = NyFrameReplay(raw);
  return result;
}

inline NyblerResult create_texture(
  NyblerDevice *device,
  const NyblerTextureDescriptor &descriptor,
  Texture *out_texture
) {
  if (!out_texture) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerTexture *raw = nullptr;
  const NyblerResult result = nybler_device_create_texture(device, &descriptor, &raw);
  if (result == NYBLER_OK) *out_texture = Texture(raw);
  return result;
}

inline NyblerResult create_compute_pipeline(
  NyblerDevice *device,
  const NyblerComputePipelineDescriptor &descriptor,
  ComputePipeline *out_pipeline
) {
  if (!out_pipeline) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerComputePipeline *raw = nullptr;
  const NyblerResult result =
    nybler_device_create_compute_pipeline(device, &descriptor, &raw);
  if (result == NYBLER_OK) *out_pipeline = ComputePipeline(raw);
  return result;
}

inline NyblerResult create_surface(
  NyblerDevice *device,
  const NyblerSurfaceDescriptor &descriptor,
  Surface *out_surface
) {
  if (!out_surface) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerSurface *raw = nullptr;
  const NyblerResult result =
    nybler_device_create_surface(device, &descriptor, &raw);
  if (result == NYBLER_OK) *out_surface = Surface(raw);
  return result;
}

inline NyblerResult create_surface_ex(
  NyblerDevice *device,
  const NySurfaceDescriptorEx &descriptor,
  Surface *out_surface
) {
  if (!out_surface) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerSurface *raw = nullptr;
  const NyblerResult result =
    nybler_device_create_surface_ex(device, &descriptor, &raw);
  if (result == NYBLER_OK) *out_surface = Surface(raw);
  return result;
}

inline NyblerResult create_command_encoder(
  NyblerDevice *device,
  CommandEncoder *out_encoder
) {
  if (!out_encoder) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerCommandEncoder *raw = nullptr;
  const NyblerResult result = nybler_device_create_command_encoder(device, &raw);
  if (result == NYBLER_OK) *out_encoder = CommandEncoder(raw);
  return result;
}

inline Queue device_queue(NyblerDevice *device) {
  return Queue(nybler_device_get_queue(device));
}

inline NyblerResult create_picture(NyPicture *out_picture) {
  if (!out_picture) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerDisplayList *raw = nullptr;
  const NyblerResult result = nybler_display_list_create(&raw);
  if (result == NYBLER_OK) *out_picture = NyPicture(raw);
  return result;
}

inline NyblerResult create_picture(NyblerLayout *layout, NyPicture *out_picture) {
  if (!out_picture) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerDisplayList *raw = nullptr;
  const NyblerResult result = nybler_layout_display_list(layout, &raw);
  if (result == NYBLER_OK) *out_picture = NyPicture(raw);
  return result;
}

inline NyblerResult create_picture_into(NyblerLayout *layout, NyPicture &picture) {
  return nybler_layout_display_list_into(layout, picture.native_handle());
}

inline NyblerResult create_vertex_arena(
  NyblerDevice *device,
  const NyblerVertexArenaDescriptor &descriptor,
  NyVertexArena *out_arena
) {
  if (!out_arena) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerVertexArena *raw = nullptr;
  const NyblerResult result =
    nybler_vertex_arena_create(device, &descriptor, &raw);
  if (result == NYBLER_OK) *out_arena = NyVertexArena(raw);
  return result;
}

inline NyblerResult create_font(
  NyblerDevice *device,
  const char *font_path,
  float font_size,
  NyFont *out_font
) {
  if (!out_font) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerTextRenderer *raw = nullptr;
  const NyblerResult result =
    nybler_text_renderer_create(device, font_path, font_size, &raw);
  if (result == NYBLER_OK) *out_font = NyFont(raw);
  return result;
}

inline NyblerResult create_font_ex(
  NyblerDevice *device,
  const NyblerTextRendererDescriptorEx &descriptor,
  NyFont *out_font
) {
  if (!out_font) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerTextRenderer *raw = nullptr;
  const NyblerResult result =
    nybler_text_renderer_create_ex(device, &descriptor, &raw);
  if (result == NYBLER_OK) *out_font = NyFont(raw);
  return result;
}

inline NyblerResult create_canvas(NyblerDevice *device, NyCanvas *out_canvas) {
  if (!out_canvas) return NYBLER_ERROR_INVALID_ARGUMENT;
  NyblerPainter *raw = nullptr;
  const NyblerResult result = nybler_painter_create(device, &raw);
  if (result == NYBLER_OK) *out_canvas = NyCanvas(raw);
  return result;
}

}  // namespace nybler

#endif /* NYBLER_NYBLER_HPP */
