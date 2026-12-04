/* gpu_check.h -- native Linux: why the GPU renderer can't start (N3.14;
 * src/gpu_check.c, built on Linux only). */
#ifndef CONKER_GPU_CHECK_H
#define CONKER_GPU_CHECK_H
#if !defined(_WIN32)
#include <stddef.h>

typedef enum {
    GPU_OK,         /* a GPU device DXVK 3.1 can use */
    GPU_NO_VULKAN,  /* no loader, or no Vulkan instance */
    GPU_NO_DEVICE,  /* Vulkan, but no device at all */
    GPU_CPU_ONLY,   /* only a CPU device fit for DXVK (llvmpipe): far too slow */
    GPU_TOO_OLD,    /* devices, none fit: the driver is too old */
} GpuCheck;

/* Asks Vulkan; what = the result's device and driver ("" when none). */
GpuCheck gpu_check_vulkan(char *what, size_t n);
const char *gpu_check_word(GpuCheck c);
/* `conker --gpu-check`: one line on stdout, 0 = ok, 1 = not. */
int gpu_check_cli(void);
/* The window thread, once the GPU renderer did not start: the message box. */
void gpu_check_on_fail(void);
/* `conker --message-box <title> <text> <button 0> [<button 1>]`: the box in
 * a process of its own; exit code = the button's number, 255 = no box. */
int gpu_check_box_cli(int argc, char **argv);

#endif
#endif
