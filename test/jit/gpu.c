// Headless Linux timing host. Keep Tidal Halo's buffers, barriers and fence
// handling in one place. Only intercept its single Vulkan compute dispatch.
#define _POSIX_C_SOURCE 200809L
#include <vulkan/vulkan.h>

static VkQueryPool timestamps;
static void measured_dispatch(VkCommandBuffer cmd, uint32_t x, uint32_t y, uint32_t z) {
    vkCmdResetQueryPool(cmd, timestamps, 0, 2);
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, timestamps, 0);
    vkCmdDispatch(cmd, x, y, z);
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, timestamps, 1);
}

#define vkCmdDispatch measured_dispatch
#define main tidal_halo_viewer_main
#include "../../samples/spirv/viewer.c"
#undef main
#undef vkCmdDispatch

static uint64_t steady_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return 1000000000ull * t.tv_sec + t.tv_nsec;
}

typedef struct { uint64_t ns, ticks; } Sample;

int main(int argc, char **argv) {
    require(argc == 6, "gpu <shader.spv> <intel|nvidia> <state words> <warmup> <frames>");
    const unsigned warmup = number(argv[4], 1, 10000), frames = number(argv[5], 1, 10000);
    Sample *samples = calloc(frames, sizeof(*samples));
    require(samples != NULL, "No sample storage");
    stride = number(argv[3], 3, 64);
    pixels = width * height;
    viewX = width / 2;
    viewY = height / 2;
    Host h = {0};
    init(&h, argv[1]);

    VkPhysicalDeviceDriverProperties driver = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 device = {
        .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &driver
    };
    vkGetPhysicalDeviceProperties2(h.physical, &device);
    VkPhysicalDeviceProperties *p = &device.properties;
    require((!strcmp(argv[2], "intel") && p->vendorID == 0x8086 &&
             p->deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU) ||
            (!strcmp(argv[2], "nvidia") && p->vendorID == 0x10de &&
             p->deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU), "Unexpected Vulkan device");
    VkQueueFamilyProperties queues[64];
    uint32_t n = 64;
    vkGetPhysicalDeviceQueueFamilyProperties(h.physical, &n, queues);
    require(h.family < n, "Invalid Vulkan queue family");
    const unsigned bits = queues[h.family].timestampValidBits;
    require(bits && bits <= 64 && p->limits.timestampPeriod > 0, "Queue timestamps unavailable");
    const uint64_t mask = UINT64_MAX >> (64 - bits);
    fprintf(stderr, "device=%s\ndriver=%s %s\nvendor=%04x\nid=%04x\nqueue=%u\nbits=%u\nperiod_ns=%.12g\n",
            p->deviceName, driver.driverName, driver.driverInfo, p->vendorID, p->deviceID,
            h.family, bits, p->limits.timestampPeriod);

    VkQueryPoolCreateInfo pool = {.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
                                  .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2};
    VK(vkCreateQueryPool(h.device, &pool, NULL, &timestamps));
    check_animation(&h);
    // Restore the default camera and palette. Frame zero clears coroutine state.
    viewX = width / 2;
    viewY = height / 2;
    palette = 0;
    uint64_t begin = 0;
    for (unsigned i = 0; i < warmup + frames; ++i) {
        uint64_t start = steady_ns();
        if (i == warmup) begin = start;
        render(&h, i, i * 20);
        uint64_t end = steady_ns();
        // render waits on the submission fence. Read both values before the
        // next command buffer resets them. No queries are in flight at teardown.
        uint64_t t[2];
        VK(vkGetQueryPoolResults(h.device, timestamps, 0, 2, sizeof(t), t, sizeof(t[0]),
                                 VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
        if (i >= warmup) samples[i - warmup] = (Sample){end - start, (t[1] - t[0]) & mask};
    }
    const uint64_t elapsed = steady_ns() - begin;
    fprintf(stderr, "elapsed_ns=%llu\nfinal_image=%08x\n", (unsigned long long)elapsed, fingerprint(&h));
    VK(vkQueueWaitIdle(h.queue));
    vkDestroyQueryPool(h.device, timestamps, NULL);
    destroy(&h);
    puts("frame,render_ns,gpu_ticks");
    for (unsigned i = 0; i < frames; ++i)
        printf("%u,%llu,%llu\n", warmup + i, (unsigned long long)samples[i].ns,
               (unsigned long long)samples[i].ticks);
    free(samples);
    return 0;
}
