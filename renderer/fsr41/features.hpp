// Keep WebGPU's requested features and enable the precision capabilities
// consumed by AMD's provider on this logical device. Never modify the caller's
// pNext nodes.
struct FeatureChain {
  std::vector<std::vector<uint64_t>> nodes;
  std::vector<const char *> extensions;
  VkPhysicalDeviceFeatures core{};
  VkPhysicalDeviceFeatures2 available{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
  VkPhysicalDeviceVulkan11Features f11{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES};
  VkPhysicalDeviceVulkan12Features f12{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
  VkPhysicalDeviceVulkan13Features f13{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
  VkPhysicalDeviceShaderFloat16Int8Features precision{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES};
  VkPhysicalDeviceShaderIntegerDotProductFeatures dots{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_FEATURES};
  VkPhysicalDevice16BitStorageFeatures st16{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_16BIT_STORAGE_FEATURES};
  VkPhysicalDevice8BitStorageFeatures st8{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_8BIT_STORAGE_FEATURES};
  VkPhysicalDeviceSubgroupSizeControlFeatures subgroups{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_FEATURES};
  VkPhysicalDeviceComputeShaderDerivativesFeaturesKHR derivatives{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_KHR};
  VkPhysicalDeviceCoherentMemoryFeaturesAMD coherent{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COHERENT_MEMORY_FEATURES_AMD};
#ifdef VK_EXT_shader_float8
  VkPhysicalDeviceShaderFloat8FeaturesEXT fp8{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT8_FEATURES_EXT};
#endif
  VkPhysicalDeviceCooperativeMatrixFeaturesKHR cooperative{
      VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COOPERATIVE_MATRIX_FEATURES_KHR};
  const void *head{};
  VkBaseOutStructure *get(VkStructureType s) {
    for (auto p = (VkBaseOutStructure *)head; p; p = p->pNext)
      if (p->sType == s)
        return p;
    return nullptr;
  }
  template <class T> void add(T &node) {
    node.pNext = const_cast<void *>(head);
    head = &node;
  }
  bool enable(Instance inst, VkPhysicalDevice gpu, VkDeviceCreateInfo &di) {
    auto properties = (PFN_vkGetPhysicalDeviceProperties)inst.get(
        inst.handle, "vkGetPhysicalDeviceProperties");
    VkPhysicalDeviceProperties props{};
    properties(gpu, &props);
    if (props.vendorID != 0x1002 || props.apiVersion < VK_API_VERSION_1_3)
      return false;
    auto query = (PFN_vkGetPhysicalDeviceFeatures2)inst.get(
        inst.handle, "vkGetPhysicalDeviceFeatures2");
    auto enumerate = (PFN_vkEnumerateDeviceExtensionProperties)inst.get(
        inst.handle, "vkEnumerateDeviceExtensionProperties");
    uint32_t count = 0;
    enumerate(gpu, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> support(count);
    enumerate(gpu, nullptr, &count, support.data());
    extensions.assign(di.ppEnabledExtensionNames,
                      di.ppEnabledExtensionNames + di.enabledExtensionCount);
    auto extension = [&](const char *name) {
      for (auto s : extensions)
        if (!std::strcmp(s, name))
          return true;
      for (auto &s : support)
        if (!std::strcmp(s.extensionName, name)) {
          extensions.push_back(name);
          return true;
        }
      return false;
    };
    std::vector<const VkBaseInStructure *> original;
    for (auto p = (const VkBaseInStructure *)di.pNext; p; p = p->pNext)
      original.push_back(p);
    for (auto it = original.rbegin(); it != original.rend(); ++it) {
      auto p = *it;
      size_t len = 0;
      switch (p->sType) {
      case VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO:
        len = sizeof(VkLayerDeviceCreateInfo);
        break;
#include "feature_sizes.inc"
      default:
        std::fprintf(stderr,
                     "[fsr41] unsupported device creation structure %u\n",
                     p->sType);
        return false;
      }
      auto &block = nodes.emplace_back((len + 7) / 8);
      std::memcpy(block.data(), p, len);
      auto n = (VkBaseOutStructure *)block.data();
      n->pNext = (VkBaseOutStructure *)head;
      head = n;
    }
    available.pNext = &f11;
    f11.pNext = &f12;
    f12.pNext = &f13;
    query(gpu, &available);
    if (!f12.shaderFloat16 || !f12.shaderInt8 || !f13.shaderIntegerDotProduct)
      return false;
    auto existing11 = (VkPhysicalDeviceVulkan11Features *)get(f11.sType);
    auto existing12 = (VkPhysicalDeviceVulkan12Features *)get(f12.sType);
    auto existing13 = (VkPhysicalDeviceVulkan13Features *)get(f13.sType);
    auto extra = [&](auto &data, bool wanted = true) {
      if (!wanted)
        return;
      VkPhysicalDeviceFeatures2 q{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,
                                  &data};
      query(gpu, &q);
      if (auto old = get(data.sType)) {
        auto next = old->pNext;
        std::memcpy(old, &data, sizeof(data));
        old->pNext = next;
      } else
        add(data);
    };
    if (existing11) {
      existing11->storageBuffer16BitAccess = f11.storageBuffer16BitAccess;
      existing11->uniformAndStorageBuffer16BitAccess =
          f11.uniformAndStorageBuffer16BitAccess;
    } else {
      extension("VK_KHR_16bit_storage");
      extra(st16);
    }
    if (existing12) {
      existing12->shaderFloat16 = f12.shaderFloat16;
      existing12->shaderInt8 = f12.shaderInt8;
      existing12->storageBuffer8BitAccess = f12.storageBuffer8BitAccess;
      existing12->uniformAndStorageBuffer8BitAccess =
          f12.uniformAndStorageBuffer8BitAccess;
    } else {
      extension("VK_KHR_shader_float16_int8");
      extra(precision);
      extension("VK_KHR_8bit_storage");
      extra(st8);
    }
    if (existing13) {
      existing13->shaderIntegerDotProduct = f13.shaderIntegerDotProduct;
      existing13->subgroupSizeControl = f13.subgroupSizeControl;
      existing13->computeFullSubgroups = f13.computeFullSubgroups;
    } else {
      extension("VK_KHR_shader_integer_dot_product");
      extra(dots);
      extension("VK_EXT_subgroup_size_control");
      extra(subgroups);
    }
    if (extension("VK_KHR_compute_shader_derivatives"))
      extra(derivatives);
#ifdef VK_EXT_shader_float8
    if (extension("VK_EXT_shader_float8"))
      extra(fp8);
#endif
    if (extension("VK_KHR_cooperative_matrix"))
      extra(cooperative);
    if (extension("VK_AMD_device_coherent_memory"))
      extra(coherent);
    auto feat = (VkPhysicalDeviceFeatures2 *)get(
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2);
    if (di.pEnabledFeatures)
      core = *di.pEnabledFeatures;
    auto &enabled = feat ? feat->features : core;
    enabled.shaderStorageImageReadWithoutFormat =
        available.features.shaderStorageImageReadWithoutFormat;
    enabled.shaderStorageImageWriteWithoutFormat =
        available.features.shaderStorageImageWriteWithoutFormat;
    enabled.shaderInt16 = available.features.shaderInt16;
    if (!feat)
      di.pEnabledFeatures = &core;
    di.pNext = head;
    di.enabledExtensionCount = uint32_t(extensions.size());
    di.ppEnabledExtensionNames = extensions.data();
    return true;
  }
};