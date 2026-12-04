/* Native Linux build (N3.10): <psapi.h> for the F2 menu's memory line
 * (overlay.cpp mem_tick, --debug): the process's resident memory from
 * /proc/self/statm (src/compat/winui_posix.cpp). */
#ifndef CONKER_POSIX_PSAPI_H
#define CONKER_POSIX_PSAPI_H
#include "windows.h"
#if defined(__cplusplus)
typedef struct _PROCESS_MEMORY_COUNTERS {
    DWORD  cb;
    DWORD  PageFaultCount;
    SIZE_T PeakWorkingSetSize;
    SIZE_T WorkingSetSize;
    SIZE_T QuotaPeakPagedPoolUsage;
    SIZE_T QuotaPagedPoolUsage;
    SIZE_T QuotaPeakNonPagedPoolUsage;
    SIZE_T QuotaNonPagedPoolUsage;
    SIZE_T PagefileUsage;
    SIZE_T PeakPagefileUsage;
} PROCESS_MEMORY_COUNTERS, *PPROCESS_MEMORY_COUNTERS;
BOOL GetProcessMemoryInfo(HANDLE process, PROCESS_MEMORY_COUNTERS *pmc, DWORD size);
#endif
#endif
