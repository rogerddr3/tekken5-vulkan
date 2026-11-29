#define PLATFORM_WINDOWS
#define VK_NO_PROTOTYPES
#include "api/include/ffx_api_loader.h"
#include "api/include/vk/ffx_api_vk.h"
#include "upscalers/include/ffx_upscale.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <limits>
#include <vector>
namespace sdk {
static ffxFunctions fn{};
static ffxContext context{};
static ffxCreateContextDescUpscale createDesc{};
static ffxCreateBackendVKDesc backend{};
static ffxCreateContextDescUpscaleVersion version{};
static ffxOverrideVersion selected{};
static HMODULE loader{};
static bool load(const wchar_t *folder) {
  if (loader)
    return fn.CreateContext && fn.Query && fn.Dispatch && fn.DestroyContext;
  const auto file =
      std::filesystem::path(folder) / L"amd_fidelityfx_loader_vk.dll";
  loader = LoadLibraryExW(file.c_str(), nullptr,
                          LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                              LOAD_LIBRARY_SEARCH_SYSTEM32);
  if (!loader)
    return false;
  ffxLoadFunctions(&fn, loader);
  return fn.CreateContext && fn.Query && fn.Dispatch && fn.DestroyContext;
}
static bool start(VkDevice device, VkPhysicalDevice gpu,
                  PFN_vkGetDeviceProcAddr gdpa, const wchar_t *path, unsigned w,
                  unsigned h, unsigned ow, unsigned oh) {
  if (!load(path))
    return false;
  backend = {{FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK, nullptr},
             {device, gpu, gdpa}};
  uint64_t count = 0;
  ffxQueryDescGetVersions versions{
      {FFX_API_QUERY_DESC_TYPE_GET_VERSIONS, nullptr},
      FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE,
      &backend.deviceContext,
      &count,
      nullptr,
      nullptr};
  auto rc = fn.Query(nullptr, &versions.header);
  if (rc || !count || count > 128) {
    std::fprintf(stderr, "[fsr41] provider query returned %u (%llu entries)\n",
                 rc, (unsigned long long)count);
    return false;
  }
  std::vector<uint64_t> ids(count);
  std::vector<const char *> names(count);
  versions.versionIds = ids.data();
  versions.versionNames = names.data();
  if (fn.Query(nullptr, &versions.header))
    return false;
  size_t idx = 0;
  for (; idx < count; ++idx)
    if (names[idx] && std::strstr(names[idx], "4.1."))
      break;
  if (idx == count) {
    for (auto name : names)
      std::fprintf(stderr, "[fsr41] available provider: %s\n",
                   name ? name : "?");
    return false;
  }
  selected = {{FFX_API_DESC_TYPE_OVERRIDE_VERSION, &backend.header}, ids[idx]};
  version = {
      {FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION, &selected.header},
      FFX_UPSCALER_VERSION};
  createDesc = {{FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, &version.header},
                FFX_UPSCALE_ENABLE_AUTO_EXPOSURE |
                    FFX_UPSCALE_ENABLE_DEPTH_INVERTED |
                    FFX_UPSCALE_ENABLE_DEPTH_INFINITE,
                {w, h},
                {ow, oh},
                nullptr};
  rc = fn.CreateContext(&context, &createDesc.header, nullptr);
  if (rc) {
    std::fprintf(stderr, "[fsr41] context creation error %u\n", rc);
    return false;
  }
  ffxQueryGetProviderVersion actual{
      {FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION, nullptr}, 0, nullptr};
  if (fn.Query(&context, &actual.header) ||
      actual.versionId != selected.versionId) {
    fn.DestroyContext(&context, nullptr);
    context = nullptr;
    return false;
  }
  std::fprintf(stderr, "[fsr41] AMD Vulkan provider %s, %ux%u -> %ux%u\n",
               actual.versionName, w, h, ow, oh);
  return true;
}
static void stop() {
  if (context) {
    fn.DestroyContext(&context, nullptr);
    context = nullptr;
  }
}
static bool run(VkCommandBuffer cmd, const FfxApiResource *images, float jx,
                float jy, bool reset) {
  ffxDispatchDescUpscale d{};
  d.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
  d.commandList = cmd;
  d.color = images[0];
  d.depth = images[1];
  d.motionVectors = images[2];
  d.reactive = images[3];
  d.output = images[4];
  d.jitterOffset = {jx, jy};
  d.renderSize = createDesc.maxRenderSize;
  d.upscaleSize = createDesc.maxUpscaleSize;
  d.motionVectorScale = {float(d.renderSize.width), float(d.renderSize.height)};
  d.frameTimeDelta = 1000.f / 60;
  d.preExposure = 1;
  d.reset = reset;
  d.cameraNear = std::numeric_limits<float>::max();
  d.cameraFar = 0.1f;
  d.cameraFovAngleVertical = 1.04719755f;
  d.viewSpaceToMetersFactor = 1;
  auto result = fn.Dispatch(&context, &d.header);
  if (result)
    std::fprintf(stderr, "[fsr41] dispatch failed (%u)\n", result);
  return !result;
}
} // namespace sdk
