#include "aviso_de_caida.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dbghelp.h>

#include <cstdio>
#include <cstdlib>

namespace taqui::app {
namespace {

LONG WINAPI al_caer(EXCEPTION_POINTERS* info) {
    std::fprintf(stderr, "== CAIDA: código 0x%08lX en 0x%p\n", info->ExceptionRecord->ExceptionCode,
                 info->ExceptionRecord->ExceptionAddress);
    if (info->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && info->ExceptionRecord->NumberParameters >= 2)
        std::fprintf(stderr, "== CAIDA: %s la dirección 0x%p\n",
                     info->ExceptionRecord->ExceptionInformation[0] == 0 ? "leyendo" : "escribiendo",
                     reinterpret_cast<void*>(info->ExceptionRecord->ExceptionInformation[1]));
    HANDLE proceso = GetCurrentProcess();
    SymSetOptions(SYMOPT_LOAD_LINES | SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS);
    SymInitialize(proceso, nullptr, TRUE);
    CONTEXT contexto = *info->ContextRecord;
    STACKFRAME64 marco{};
    marco.AddrPC.Offset = contexto.Rip;
    marco.AddrFrame.Offset = contexto.Rbp;
    marco.AddrStack.Offset = contexto.Rsp;
    marco.AddrPC.Mode = marco.AddrFrame.Mode = marco.AddrStack.Mode = AddrModeFlat;
    for (int i = 0; i < 40; ++i) {
        if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, proceso, GetCurrentThread(), &marco, &contexto, nullptr,
                         SymFunctionTableAccess64, SymGetModuleBase64, nullptr) ||
            marco.AddrPC.Offset == 0)
            break;
        const DWORD64 direccion = marco.AddrPC.Offset;
        char buffer[sizeof(SYMBOL_INFO) + 256]{};
        auto* simbolo = reinterpret_cast<SYMBOL_INFO*>(buffer);
        simbolo->SizeOfStruct = sizeof(SYMBOL_INFO);
        simbolo->MaxNameLen = 255;
        DWORD64 desplazamiento = 0;
        IMAGEHLP_MODULE64 modulo{};
        modulo.SizeOfStruct = sizeof(modulo);
        const bool hay_modulo = SymGetModuleInfo64(proceso, direccion, &modulo);
        if (SymFromAddr(proceso, direccion, &desplazamiento, simbolo))
            std::fprintf(stderr, "== CAIDA #%d %s %s+0x%llX\n", i, hay_modulo ? modulo.ModuleName : "?", simbolo->Name,
                         static_cast<unsigned long long>(desplazamiento));
        else
            std::fprintf(stderr, "== CAIDA #%d %s 0x%llX\n", i, hay_modulo ? modulo.ModuleName : "?",
                         static_cast<unsigned long long>(direccion));
    }
    std::fflush(stderr);
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void instalar_aviso_de_caida() {
    char valor[2];
    size_t largo = 0;
    if (getenv_s(&largo, valor, sizeof valor, "TAQUI_AVISO_DE_CAIDA") != 0 || largo == 0) return;
    SetUnhandledExceptionFilter(al_caer);
}

}  // namespace taqui::app
#else
namespace taqui::app {
void instalar_aviso_de_caida() {}
}  // namespace taqui::app
#endif
