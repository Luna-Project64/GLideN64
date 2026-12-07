#include "GLideN64_windows.h"

HWND		hWnd = {};
DWORD       hWndThread;
HWND		hStatusBar;
HWND		hToolBar;
HINSTANCE	hInstance;

#ifdef WTL_UI
void ConfigInit(void* hinst);
void ConfigCleanup(void);
#endif

extern "C" {
    __declspec(dllexport) DWORD NvOptimusEnablement = 1;
    __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

namespace egl
{
    // extern void AllocateCurrentThread();
    extern void DeallocateCurrentThread();
}

#ifdef DOWS
#include <dlfcn.h>
#include <stdlib.h>

extern BOOL WINAPI DllMain( HINSTANCE hinst, DWORD reason, LPVOID reserved );

extern "C" void dows_dll_register(const char* name, void* dllMain, HMODULE hm);

__attribute__((visibility("hidden"))) IMAGE_DOS_HEADER __ImageBase;

__attribute__((constructor))
static void _enter()
{
    Dl_info info;
    if (!dladdr((void *)_enter, &info))
        abort();

    dows_dll_register(info.dli_fname, (void*) DllMain, (HMODULE) &__ImageBase);
}
#endif

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD dwReason, LPVOID lpvReserved)
{
#ifdef WTL_UI
    if (dwReason == DLL_PROCESS_ATTACH)
    {
        hInstance = hinstDLL;
        ConfigInit(hinstDLL);
    }
    else if (dwReason == DLL_PROCESS_DETACH)
    {
        ConfigCleanup();
    }
#else
    hInstance = hinstDLL;
#endif


    switch (dwReason) {
    case DLL_PROCESS_ATTACH:
        break;
    case DLL_PROCESS_DETACH:
        break;
    case DLL_THREAD_ATTACH:
        // egl::AllocateCurrentThread();
        break;
    case DLL_THREAD_DETACH:
#ifndef DOWS
        egl::DeallocateCurrentThread();
#endif
        break;
    default:
        // Do nothing
        break;
    }

	return TRUE;
}
