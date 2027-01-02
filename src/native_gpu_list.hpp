#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

// Names of the Vulkan graphics cards of this PC, for the launcher and the
// in-game menu (gpu_adapter in config/settings.ini). The Vulkan loader is
// opened at run time, so nothing links against it; without one the list is empty.
namespace kon {
namespace gpu_list_detail {
using VkResult = std::int32_t;
using VkInstance = void*;
using VkPhysicalDevice = void*;
struct VkApplicationInfo {
    std::uint32_t sType;
    const void* pNext;
    const char* appName;
    std::uint32_t appVer;
    const char* engineName;
    std::uint32_t engineVer;
    std::uint32_t apiVersion;
};
struct VkInstanceCreateInfo {
    std::uint32_t sType;
    const void* pNext;
    std::uint32_t flags;
    const VkApplicationInfo* appInfo;
    std::uint32_t layerCount;
    const char* const* layers;
    std::uint32_t extCount;
    const char* const* exts;
};
struct VkPhysicalDevicePropertiesPrefix {
    std::uint32_t apiVersion, driverVersion, vendorID, deviceID, deviceType;
    char deviceName[256];
    std::uint8_t pad[1024];
};
#ifdef _WIN32
#define KON_VK_CALL WINAPI
#else
#define KON_VK_CALL
#endif
using CreateInstFn = VkResult(KON_VK_CALL*)(const VkInstanceCreateInfo*, const void*, VkInstance*);
using DestroyInstFn = void(KON_VK_CALL*)(VkInstance, const void*);
using EnumDevFn = VkResult(KON_VK_CALL*)(VkInstance, std::uint32_t*, VkPhysicalDevice*);
using GetPropsFn = void(KON_VK_CALL*)(VkPhysicalDevice, VkPhysicalDevicePropertiesPrefix*);
#undef KON_VK_CALL

inline std::vector<std::string> list(CreateInstFn create, DestroyInstFn destroy, EnumDevFn enumerate, GetPropsFn properties) {
    std::vector<std::string> names;
    if (!create || !destroy || !enumerate || !properties) return names;
    VkApplicationInfo app{0, nullptr, "kon_launcher", 1, "kon", 1, (1u << 22)};
    VkInstanceCreateInfo info{1, nullptr, 0, &app, 0, nullptr, 0, nullptr};
    VkInstance instance = nullptr;
    if (create(&info, nullptr, &instance) != 0 || !instance) return names;
    std::uint32_t count = 0;
    if (enumerate(instance, &count, nullptr) == 0 && count > 0 && count <= 16) {
        std::vector<VkPhysicalDevice> devices(count);
        if (enumerate(instance, &count, devices.data()) == 0) {
            for (auto device : devices) {
                VkPhysicalDevicePropertiesPrefix props{};
                properties(device, &props);
                props.deviceName[255] = '\0';
                std::string name(props.deviceName);
                if (!name.empty() && std::find(names.begin(), names.end(), name) == names.end())
                    names.push_back(std::move(name));
            }
        }
    }
    destroy(instance, nullptr);
    return names;
}
} // namespace gpu_list_detail

inline std::vector<std::string> vulkan_gpu_names() {
    using namespace gpu_list_detail;
    std::vector<std::string> names;
#ifdef _WIN32
    HMODULE loader = LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!loader) return names;
    names = list(reinterpret_cast<CreateInstFn>(GetProcAddress(loader, "vkCreateInstance")),
                 reinterpret_cast<DestroyInstFn>(GetProcAddress(loader, "vkDestroyInstance")),
                 reinterpret_cast<EnumDevFn>(GetProcAddress(loader, "vkEnumeratePhysicalDevices")),
                 reinterpret_cast<GetPropsFn>(GetProcAddress(loader, "vkGetPhysicalDeviceProperties")));
    FreeLibrary(loader);
#else
    void* loader = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!loader) return names;
    names = list(reinterpret_cast<CreateInstFn>(dlsym(loader, "vkCreateInstance")),
                 reinterpret_cast<DestroyInstFn>(dlsym(loader, "vkDestroyInstance")),
                 reinterpret_cast<EnumDevFn>(dlsym(loader, "vkEnumeratePhysicalDevices")),
                 reinterpret_cast<GetPropsFn>(dlsym(loader, "vkGetPhysicalDeviceProperties")));
    dlclose(loader);
#endif
    return names;
}
} // namespace kon
