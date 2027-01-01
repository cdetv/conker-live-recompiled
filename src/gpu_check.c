/* gpu_check.c -- native Linux: why the GPU renderer can't start (piece
 * N3.14; the user, 2026-12-01: "Yes, add it", built in session 13).
 *
 * DXVK 3.1.1 wants a Vulkan 1.3 device with features an older driver lacks
 * (dxvk_device_info.cpp, featureRequired: VK_KHR_load_store_op_none,
 * maintenance5 / 6, robustness2, depth clip enable, the swap chain); below
 * that it finds no adapter and the game quietly drew on the CPU renderer,
 * far too slow to play. This file asks Vulkan itself (the loader through
 * dlopen, so a PC without Vulkan still starts) which case it is:
 *   - the game: once the GPU renderer did not start, the window thread
 *     calls gpu_check_on_fail (fb_present_sdl3.c's
 *     xbox_FramebufferWindowOnGpuFail, set up in main.c): a message box
 *     says why, in the player's language, with Continue / Quit. Only then:
 *     DXVK's own start is the judge, this only explains it.
 *   - the launcher: `conker --gpu-check` prints one line and ends with 0
 *     (a GPU device DXVK can use: "ok <device>") or 1 ("too-old <device>",
 *     "cpu-only <device>", "no-device", "no-vulkan"); it says so above
 *     Play in its own words.
 * Linux only: CMakeLists.txt builds it in the non-WIN32 branch alone. Its
 * texts sit here, in src/, so scripts/check_lang.py finds them. */
#if !defined(_WIN32)

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <spawn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;
void xbox_FramebufferWindowModal(int on);   /* fb_present_sdl3.c */

#include "gpu_check.h"
#include "ui_text.h"

/* What DXVK 3.1.1 can't do without (dxvk_device_info.cpp's required
 * extensions; robustness2 as EXT or the newer KHR). From Vulkan 1.4 the
 * first three are core: a 1.4 driver need not list them. */
static const char *const s_need[] = {
    "VK_KHR_load_store_op_none", "VK_KHR_maintenance5", "VK_KHR_maintenance6",
    "VK_EXT_depth_clip_enable", "VK_KHR_swapchain",
};
#define NEED_CORE_IN_1_4 3

static int has_ext(const VkExtensionProperties *e, uint32_t n, const char *name)
{
    uint32_t i;
    for (i = 0; i < n; i++)
        if (!strcmp(e[i].extensionName, name))
            return 1;
    return 0;
}

/* "AMD Radeon RX 6600 (RADV NAVI23), radv Mesa 24.3.4" into out. */
static void describe(const VkPhysicalDeviceProperties *p,
                     const VkPhysicalDeviceDriverProperties *d, char *out, size_t n)
{
    if (d && d->driverName[0])
        snprintf(out, n, "%s, %s %s", p->deviceName, d->driverName, d->driverInfo);
    else
        snprintf(out, n, "%s, Vulkan %u.%u", p->deviceName,
                 VK_API_VERSION_MAJOR(p->apiVersion), VK_API_VERSION_MINOR(p->apiVersion));
}

GpuCheck gpu_check_vulkan(char *what, size_t n)
{
    void *lib;
    PFN_vkGetInstanceProcAddr gipa;
    PFN_vkCreateInstance create;
    PFN_vkDestroyInstance destroy;
    PFN_vkEnumeratePhysicalDevices list;
    PFN_vkGetPhysicalDeviceProperties props;
    PFN_vkGetPhysicalDeviceProperties2 props2;
    PFN_vkEnumerateDeviceExtensionProperties exts;
    VkApplicationInfo app;
    VkInstanceCreateInfo ci;
    VkInstance inst = VK_NULL_HANDLE;
    VkPhysicalDevice dev[16];
    uint32_t count = 16, i;
    GpuCheck result = GPU_NO_DEVICE;
    int best = -1;          /* the result's device: a GPU before a CPU one */

    if (what && n)
        what[0] = '\0';
    lib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!lib)
        return GPU_NO_VULKAN;
    gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    create = gipa ? (PFN_vkCreateInstance)gipa(VK_NULL_HANDLE, "vkCreateInstance") : NULL;
    memset(&app, 0, sizeof app);
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "conker gpu check";
    app.apiVersion = VK_API_VERSION_1_3;
    memset(&ci, 0, sizeof ci);
    ci.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ci.pApplicationInfo = &app;
    if (!create || create(&ci, NULL, &inst) != VK_SUCCESS) {
        dlclose(lib);
        return GPU_NO_VULKAN;
    }
    destroy = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");
    list = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    props = (PFN_vkGetPhysicalDeviceProperties)gipa(inst, "vkGetPhysicalDeviceProperties");
    props2 = (PFN_vkGetPhysicalDeviceProperties2)gipa(inst, "vkGetPhysicalDeviceProperties2");
    exts = (PFN_vkEnumerateDeviceExtensionProperties)gipa(inst, "vkEnumerateDeviceExtensionProperties");
    if (!list || !props || !exts || list(inst, &count, dev) < 0)
        count = 0;
    for (i = 0; i < count; i++) {
        VkPhysicalDeviceProperties p;
        VkPhysicalDeviceDriverProperties d;
        VkPhysicalDeviceProperties2 p2;
        VkExtensionProperties e[512];
        uint32_t ne = 512, k;
        int ok, cpu;
        GpuCheck mine;

        props(dev[i], &p);
        memset(&d, 0, sizeof d);
        d.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES;
        memset(&p2, 0, sizeof p2);
        p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        p2.pNext = &d;
        if (props2 && p.apiVersion >= VK_API_VERSION_1_1)
            props2(dev[i], &p2);
        if (exts(dev[i], NULL, &ne, e) < 0)
            ne = 0;
        ok = p.apiVersion >= VK_API_VERSION_1_3
             && (has_ext(e, ne, "VK_EXT_robustness2") || has_ext(e, ne, "VK_KHR_robustness2"));
        for (k = 0; ok && k < sizeof s_need / sizeof s_need[0]; k++)
            ok = has_ext(e, ne, s_need[k])
                 || (k < NEED_CORE_IN_1_4 && p.apiVersion >= VK_MAKE_API_VERSION(0, 1, 4, 0));
        cpu = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
        mine = !ok ? GPU_TOO_OLD : cpu ? GPU_CPU_ONLY : GPU_OK;
        fprintf(stderr, "[GPUCHECK] device %u: %s (type %d, Vulkan %u.%u.%u): %s\n", i,
                p.deviceName, (int)p.deviceType, VK_API_VERSION_MAJOR(p.apiVersion),
                VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion),
                mine == GPU_OK ? "fit for DXVK" : mine == GPU_CPU_ONLY
                ? "fit, but a CPU device" : "too old for DXVK 3.1");
        /* The result: the best device's (fit GPU, fit CPU device, too old),
         * the first of a kind; its name and driver into what. */
        {
            static const int rank[] = { 3 /* OK */, 0, 0, 2 /* CPU_ONLY */, 1 /* TOO_OLD */ };
            if (best < 0 || rank[mine] > rank[result]) {
                result = mine;
                best = (int)i;
                if (what && n)
                    describe(&p, d.driverName[0] ? &d : NULL, what, n);
            }
        }
    }
    if (destroy)
        destroy(inst, NULL);
    dlclose(lib);
    return result;
}

const char *gpu_check_word(GpuCheck c)
{
    switch (c) {
    case GPU_OK:        return "ok";
    case GPU_NO_VULKAN: return "no-vulkan";
    case GPU_NO_DEVICE: return "no-device";
    case GPU_CPU_ONLY:  return "cpu-only";
    case GPU_TOO_OLD:   return "too-old";
    }
    return "?";
}

/* `conker --gpu-check` (main.c), for the launcher. */
int gpu_check_cli(void)
{
    char what[512];
    GpuCheck c = gpu_check_vulkan(what, sizeof what);
    printf("%s%s%s\n", gpu_check_word(c), what[0] ? " " : "", what);
    fflush(stdout);
    return c == GPU_OK ? 0 : 1;
}

/* SDL's X11 message box does not wrap (bug_report_posix.c met a line that
 * ran off a 1280-wide screen): line breaks every ~width columns, at a space
 * for Latin text, anywhere in wide text (Japanese: 2 columns a character,
 * no spaces). UTF-8 in and out. */
static void wrap_text(const char *in, char *out, size_t n, int width)
{
    size_t o = 0, space = (size_t)-1;
    int col = 0, col_at_space = 0;
    const unsigned char *p = (const unsigned char *)in;

    while (*p && o + 5 < n) {
        unsigned cp = *p;
        int len = 1, w;
        if (cp >= 0xF0) { len = 4; cp &= 0x07; }
        else if (cp >= 0xE0) { len = 3; cp &= 0x0F; }
        else if (cp >= 0xC0) { len = 2; cp &= 0x1F; }
        for (int k = 1; k < len && p[k]; k++)
            cp = (cp << 6) | (p[k] & 0x3F);
        w = cp >= 0x1100 && !(cp >= 0x2000 && cp < 0x2E80) ? 2 : 1;
        if (cp == '\n') {
            out[o++] = '\n';
            col = 0;
            space = (size_t)-1;
            p++;
            continue;
        }
        if (col + w > width) {
            if (space != (size_t)-1) {
                out[space] = '\n';               /* break at the last space */
                col -= col_at_space + 1;
                space = (size_t)-1;
            } else if (w == 2) {
                out[o++] = '\n';                 /* wide text: before this one */
                col = 0;
            }
        }
        if (cp == ' ') {
            space = o;
            col_at_space = col;
        }
        for (int k = 0; k < len && p[k]; k++)
            out[o++] = (char)p[k];
        p += len;
        col += w;
    }
    out[o] = '\0';
}

/* `conker --message-box <title> <text> <button 0> [<button 1>]` (native
 * Linux): one SDL message box in a process of its own; its exit code is the
 * button's number (Return: the first, Esc: the last), 255 = no box. The game
 * shows its own boxes through this: an SDL box inside the running game, on
 * its window thread, broke the game's X connection when it closed ("X
 * connection to :79 broken", either button; session 13 on Xvfb), as the
 * crash report's child (bug_report_posix.c) never met. */
int gpu_check_box_cli(int argc, char **argv)
{
    SDL_MessageBoxButtonData b[2];
    SDL_MessageBoxData d;
    int hit = -1, n;

    if (argc < 5)
        return 255;
    n = argc >= 6 ? 2 : 1;
    memset(b, 0, sizeof b);
    b[0].flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT
                 | (n == 1 ? SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT : 0);
    b[0].buttonID = 0;
    b[0].text = argv[4];
    if (n == 2) {
        b[1].flags = SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT;
        b[1].buttonID = 1;
        b[1].text = argv[5];
    }
    memset(&d, 0, sizeof d);
    d.flags = SDL_MESSAGEBOX_WARNING;
    d.title = argv[2];
    d.message = argv[3];
    d.numbuttons = n;
    d.buttons = b;
    if (!SDL_ShowMessageBox(&d, &hit)) {
        fprintf(stderr, "[GPUCHECK] no message box (%s)\n", SDL_GetError());
        return 255;
    }
    fprintf(stderr, "[GPUCHECK] the box's button: %d\n", hit);
    /* Straight out: nothing of this process's own is left to tidy, and an
     * exit's handlers have nothing to add to the answer. */
    fflush(NULL);
    _exit(hit < 0 ? 255 : hit);
}

/* The box in a child (gpu_check_box_cli); its process id, or -1. */
static pid_t box_in_child(const char *title, const char *text, const char *b0, const char *b1)
{
    char exe[PATH_MAX];
    char *args[7];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    pid_t pid;
    int st;

    if (n <= 0)
        return -1;
    exe[n] = '\0';
    args[0] = exe;
    args[1] = (char *)"--message-box";
    args[2] = (char *)title;
    args[3] = (char *)text;
    args[4] = (char *)b0;
    args[5] = (char *)b1;
    args[6] = NULL;
    fflush(NULL);
    {
        /* Only stdin / stdout / stderr: the game's own handles (its X
         * connection, DRM / Vulkan, sockets) stay its own. */
        posix_spawn_file_actions_t fa;
        int rc;
        posix_spawn_file_actions_init(&fa);
        posix_spawn_file_actions_addclosefrom_np(&fa, 3);
        rc = posix_spawn(&pid, exe, &fa, NULL, args, environ);
        posix_spawn_file_actions_destroy(&fa);
        if (rc != 0)
            return -1;
    }
    (void)st;
    return pid;
}

/* The box's answer, on a thread of its own: the window thread goes on
 * (its pictures, its events) while the box is up. Quit ends the game. */
static void *box_waiter(void *arg)
{
    pid_t pid = (pid_t)(intptr_t)arg;
    int st, hit;

    while (waitpid(pid, &st, 0) < 0)
        if (errno != EINTR)
            return NULL;
    hit = WIFEXITED(st) && WEXITSTATUS(st) <= 1 ? WEXITSTATUS(st) : -1;
    fprintf(stderr, "[GPUCHECK] the player's answer: %s (the box's process: %s %d)\n",
            hit == 1 ? "Quit" : hit == 0 ? "Continue" : "none",
            WIFEXITED(st) ? "exit" : "signal", WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st));
    xbox_FramebufferWindowModal(0);     /* the game may hold the mouse again */
    if (hit == 1) {
        extern void ExitProcess(unsigned code);
        fprintf(stderr, "[EXIT] the player quit at the graphics driver message\n");
        fflush(stderr);
        ExitProcess(0);
    }
    return NULL;
}

int gpu_check_ask(const char *text, const char *b0, const char *b1)
{
    char wrapped[2400];
    pid_t pid;
    int st = 0;

    wrap_text(text, wrapped, sizeof wrapped, 72);
    xbox_FramebufferWindowModal(1);     /* as gpu_check_on_fail: the box needs the mouse */
    pid = box_in_child("Conker: Live & Recompiled", wrapped, b0, b1);
    while (pid > 0 && waitpid(pid, &st, 0) < 0)
        if (errno != EINTR)
            pid = -1;
    xbox_FramebufferWindowModal(0);
    return pid > 0 && WIFEXITED(st) && WEXITSTATUS(st) <= 1 ? WEXITSTATUS(st) : -1;
}

/* The GPU renderer did not start (the window thread, fb_present_sdl3.c):
 * say why, Continue on the CPU renderer or Quit. */
void gpu_check_on_fail(void)
{
    char what[512], text[2048], wrapped[2400];
    GpuCheck c = gpu_check_vulkan(what, sizeof what);
    pid_t pid;
    pthread_t t;

    fprintf(stderr, "[GPUCHECK] the GPU renderer did not start: %s%s%s\n",
            gpu_check_word(c), what[0] ? " " : "", what);
    /* The menus' language table: the menus load it every frame, and with no
     * GPU renderer there are none, so T() would stay English. No menu runs
     * now to use the table meanwhile. (Japanese stays English, as in the
     * menus, until a Japanese font was found: the box's X11 font may have
     * none.) */
    ui_text_frame();
    switch (c) {
    case GPU_TOO_OLD:
        snprintf(text, sizeof text,
                 T("Your graphics driver is too old for this version of the game (%s), so it draws "
                   "on the processor, far too slowly to play.\n\nUpdate the driver (Mesa 24.3 or newer "
                   "for AMD, Mesa 25.1 for Intel, NVIDIA 575 or newer), or play the Windows version "
                   "through Proton."), what);
        break;
    case GPU_NO_VULKAN:
        snprintf(text, sizeof text, "%s",
                 T("No Vulkan graphics driver was found, so the game draws on the processor, far too "
                   "slowly to play.\n\nInstall your graphics card's Vulkan driver (Mesa's, or NVIDIA's "
                   "own), or play the Windows version through Proton."));
        break;
    case GPU_NO_DEVICE:
    case GPU_CPU_ONLY:
        snprintf(text, sizeof text, "%s",
                 T("Vulkan found no graphics card, so the game draws on the processor, far too slowly "
                   "to play.\n\nCheck that your graphics card's Vulkan driver is installed, or play the "
                   "Windows version through Proton."));
        break;
    default:
        snprintf(text, sizeof text,
                 T("The graphics card (%s) could not be used, so the game draws on the processor, far "
                   "too slowly to play.\n\nThe game's log (in the userdata/logs folder) says why."),
                 what);
        break;
    }
    wrap_text(text, wrapped, sizeof wrapped, 72);
    /* The game lets the mouse go while the box is up: a held mouse is
     * grabbed, and the box would get no click (nor, with no window manager,
     * a key). */
    xbox_FramebufferWindowModal(1);
    pid = box_in_child("Conker: Live & Recompiled", wrapped, T("Continue"), T("Quit"));
    if (pid < 0 || pthread_create(&t, NULL, box_waiter, (void *)(intptr_t)pid) != 0) {
        fprintf(stderr, "[GPUCHECK] no message box (could not start it)\n");
        xbox_FramebufferWindowModal(0);
        return;
    }
    pthread_detach(t);
}

#endif /* !_WIN32 */
