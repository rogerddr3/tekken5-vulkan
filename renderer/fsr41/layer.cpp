// Private explicit Vulkan layer, requested only by the Tekken runner in FSR 4.1
// mode. WebGPU tracks resource usage in an ordinary compute pass. Record AMD's
// commands in that pass on the same device and command buffer, without moving
// pixels to the CPU.
#include "amd_sdk.hpp"
#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vulkan/vk_layer.h>
#define EXPORT extern "C" __declspec(dllexport)
namespace {
struct Instance {
  VkInstance handle;
  PFN_vkGetInstanceProcAddr get;
};
struct Device {
  VkDevice handle;
  VkPhysicalDevice gpu;
  PFN_vkGetDeviceProcAddr get;
  PFN_vkCreateImage image;
  PFN_vkCreateComputePipelines compute;
  PFN_vkCmdBindPipeline bind;
  PFN_vkCmdDispatch dispatch;
  PFN_vkDeviceWaitIdle wait;
};
template <class H> void *key(H h) { return *reinterpret_cast<void **>(h); }
std::mutex registry;
std::unordered_map<void *, Instance> instances;
std::unordered_map<void *, Device> devices;
Device active{};
Device device(void *k) {
  std::lock_guard lock(registry);
  return devices.at(k);
}
Instance instance(void *k) {
  std::lock_guard lock(registry);
  return instances.at(k);
}
thread_local int role = -1;
thread_local VkCommandBuffer marked{};
VkPipeline marker{};
FfxApiResource images[5]{};
unsigned long long sent{};
std::atomic<bool> failed{};
template <class T> T *link(const void *chain, VkStructureType type) {
  for (auto p = (const VkBaseInStructure *)chain; p; p = p->pNext)
    if (p->sType == type && ((T *)p)->function == VK_LAYER_LINK_INFO)
      return (T *)p;
  return nullptr;
}
VkResult VKAPI_CALL instanceCreate(const VkInstanceCreateInfo *info,
                                   const VkAllocationCallbacks *alloc,
                                   VkInstance *out) {
  auto l = link<VkLayerInstanceCreateInfo>(
      info->pNext, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO);
  if (!l)
    return VK_ERROR_INITIALIZATION_FAILED;
  auto g = l->u.pLayerInfo->pfnNextGetInstanceProcAddr;
  l->u.pLayerInfo = l->u.pLayerInfo->pNext;
  auto rc =
      ((PFN_vkCreateInstance)g(nullptr, "vkCreateInstance"))(info, alloc, out);
  if (!rc) {
    std::lock_guard lock(registry);
    instances[key(*out)] = {*out, g};
  }
  return rc;
}
void VKAPI_CALL instanceDestroy(VkInstance i, const VkAllocationCallbacks *a) {
  auto k = key(i);
  auto next = instance(k);
  {
    std::lock_guard lock(registry);
    instances.erase(k);
  }
  ((PFN_vkDestroyInstance)next.get(i, "vkDestroyInstance"))(i, a);
}
#include "features.hpp"
VkResult VKAPI_CALL deviceCreate(VkPhysicalDevice gpu,
                                 const VkDeviceCreateInfo *info,
                                 const VkAllocationCallbacks *alloc,
                                 VkDevice *out) {
  auto l = link<VkLayerDeviceCreateInfo>(
      info->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO);
  if (!l)
    return VK_ERROR_INITIALIZATION_FAILED;
  auto gi = l->u.pLayerInfo->pfnNextGetInstanceProcAddr;
  auto gd = l->u.pLayerInfo->pfnNextGetDeviceProcAddr;
  l->u.pLayerInfo = l->u.pLayerInfo->pNext;
  auto inst = instance(key(gpu));
  auto make = (PFN_vkCreateDevice)gi(inst.handle, "vkCreateDevice");
  FeatureChain f;
  VkDeviceCreateInfo create = *info;
  bool eligible = f.enable(inst, gpu, create);
  VkResult rc = make(gpu, &create, alloc, out);
  if (rc)
    return rc;
#define PROC(name) (PFN_vk##name) gd(*out, "vk" #name)
  Device dev{*out,
             gpu,
             gd,
             PROC(CreateImage),
             PROC(CreateComputePipelines),
             PROC(CmdBindPipeline),
             PROC(CmdDispatch),
             PROC(DeviceWaitIdle)};
  {
    std::lock_guard lock(registry);
    devices[key(*out)] = dev;
    if (eligible)
      active = dev;
  }
  return rc;
}
void VKAPI_CALL deviceDestroy(VkDevice d, const VkAllocationCallbacks *alloc) {
  auto k = key(d);
  auto dev = device(k);
  if (active.handle == d) {
    dev.wait(d);
    sdk::stop();
    active = {};
  }
  {
    std::lock_guard lock(registry);
    devices.erase(k);
  }
  ((PFN_vkDestroyDevice)dev.get(d, "vkDestroyDevice"))(d, alloc);
}
VkResult VKAPI_CALL createImage(VkDevice d, const VkImageCreateInfo *info,
                                const VkAllocationCallbacks *alloc,
                                VkImage *out) {
  auto dev = device(key(d));
  auto rc = dev.image(d, info, alloc, out);
  if (!rc && d == active.handle && role >= 0 && role < 5)
    images[role] = ffxApiGetResourceVK(
        (void *)*out, ffxApiGetImageResourceDescriptionVK(*out, *info, 0),
        role == 4 ? FFX_API_RESOURCE_STATE_UNORDERED_ACCESS
                  : FFX_API_RESOURCE_STATE_COMPUTE_READ);
  return rc;
}
VkResult VKAPI_CALL createCompute(VkDevice d, VkPipelineCache cache, uint32_t n,
                                  const VkComputePipelineCreateInfo *info,
                                  const VkAllocationCallbacks *alloc,
                                  VkPipeline *out) {
  auto dev = device(key(d));
  auto rc = dev.compute(d, cache, n, info, alloc, out);
  if (!rc && d == active.handle && role == 5 && n == 1)
    marker = out[0];
  return rc;
}
void VKAPI_CALL bind(VkCommandBuffer cmd, VkPipelineBindPoint bp,
                     VkPipeline pipe) {
  auto dev = active.handle && key(cmd) == key(active.handle) ? active
                                                             : device(key(cmd));
  if (bp == VK_PIPELINE_BIND_POINT_COMPUTE)
    marked = (marker && pipe == marker) ? cmd : nullptr;
  dev.bind(cmd, bp, pipe);
}
float halton(unsigned i, unsigned base) {
  float v = 0, f = 1;
  while (i) {
    f /= base;
    v += f * (i % base);
    i /= base;
  }
  return v - .5f;
}
void VKAPI_CALL dispatch(VkCommandBuffer cmd, uint32_t x, uint32_t y,
                         uint32_t z) {
  auto dev = active.handle && key(cmd) == key(active.handle) ? active
                                                             : device(key(cmd));
  if (marked != cmd || !sdk::context) {
    dev.dispatch(cmd, x, y, z);
    return;
  }
  marked = nullptr;
  const bool warmup = z == 200;
  const unsigned phase = warmup ? 1 : (z + 1) / 2;
  if (!sdk::run(cmd, images, halton(phase, 2), halton(phase, 3),
                (z & 1) == 0)) {
    failed = true;
    return;
  }
  if (warmup) {
    std::fprintf(stderr, "[fsr41] AMD ML warmup submitted before gameplay\n");
    return;
  }
  if (++sent == 1 || sent == 60)
    std::fprintf(stderr,
                 "[fsr41] %llu game frames dispatched through AMD FSR 4.1\n",
                 sent);
}
PFN_vkVoidFunction deviceHook(const char *n) {
#define HOOK(name, fn)                                                         \
  if (std::strcmp(n, "vk" #name) == 0)                                         \
  return (PFN_vkVoidFunction)fn
  HOOK(CreateImage, createImage);
  HOOK(CreateComputePipelines, createCompute);
  HOOK(CmdBindPipeline, bind);
  HOOK(CmdDispatch, dispatch);
  HOOK(DestroyDevice, deviceDestroy);
  return nullptr;
}
PFN_vkVoidFunction VKAPI_CALL gdpa(VkDevice d, const char *n) {
  HOOK(GetDeviceProcAddr, gdpa);
  if (auto h = deviceHook(n))
    return h;
  auto dev = device(key(d));
  return dev.get(d, n);
}
PFN_vkVoidFunction VKAPI_CALL gipa(VkInstance i, const char *n) {
  HOOK(GetInstanceProcAddr, gipa);
  HOOK(GetDeviceProcAddr, gdpa);
  HOOK(CreateInstance, instanceCreate);
  HOOK(CreateDevice, deviceCreate);
  HOOK(DestroyInstance, instanceDestroy);
  if (auto h = deviceHook(n))
    return h;
  if (!i)
    return nullptr;
  auto inst = instance(key(i));
  return inst.get(i, n);
}
} // namespace
EXPORT VkResult VKAPI_CALL
vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *v) {
  if (!v || v->loaderLayerInterfaceVersion < 2)
    return VK_ERROR_INITIALIZATION_FAILED;
  v->loaderLayerInterfaceVersion = 2;
  v->pfnGetInstanceProcAddr = gipa;
  v->pfnGetDeviceProcAddr = gdpa;
  v->pfnGetPhysicalDeviceProcAddr = nullptr;
  return VK_SUCCESS;
}
EXPORT void tk5Tag(int r) { role = r; }
EXPORT void tk5Stop() {
  if (active.handle && sdk::context) {
    active.wait(active.handle);
    sdk::stop();
  }
  std::fill_n(images, 5, FfxApiResource{});
}
EXPORT bool tk5Start(const wchar_t *path, unsigned w, unsigned h, unsigned ow,
                     unsigned oh) {
  if (!active.handle || !marker || failed)
    return false;
  for (auto &image : images)
    if (!image.resource)
      return false;
  auto g = (PFN_vkGetDeviceProcAddr)GetProcAddress(
      GetModuleHandleW(L"vulkan-1.dll"), "vkGetDeviceProcAddr");
  const auto inst = instance(key(active.gpu));
  const auto top = (PFN_vkGetInstanceProcAddr)GetProcAddress(
      GetModuleHandleW(L"vulkan-1.dll"), "vkGetInstanceProcAddr");
  const auto enumerate = (PFN_vkEnumeratePhysicalDevices)top(
      inst.handle, "vkEnumeratePhysicalDevices");
  const auto properties = (PFN_vkGetPhysicalDeviceProperties2)top(
      inst.handle, "vkGetPhysicalDeviceProperties2");
  const auto innerProps = (PFN_vkGetPhysicalDeviceProperties2)inst.get(
      inst.handle, "vkGetPhysicalDeviceProperties2");
  VkPhysicalDeviceIDProperties target{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
  VkPhysicalDeviceProperties2 props{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &target};
  innerProps(active.gpu, &props);
  uint32_t count = 0;
  if (enumerate(inst.handle, &count, nullptr) != VK_SUCCESS)
    return false;
  std::vector<VkPhysicalDevice> visible(count);
  if (enumerate(inst.handle, &count, visible.data()) != VK_SUCCESS)
    return false;
  VkPhysicalDeviceIDProperties id{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
  props.pNext = &id;
  for (auto physical : visible) {
    properties(physical, &props);
    if (!std::memcmp(target.deviceUUID, id.deviceUUID, VK_UUID_SIZE)) {
      sent = 0;
      return sdk::start(active.handle, physical, g, path, w, h, ow, oh);
    }
  }
  return false;
}
EXPORT bool tk5Healthy() { return !failed; }
