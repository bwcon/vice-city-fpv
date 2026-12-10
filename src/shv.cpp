#include "shv.h"

#include "log.h"

namespace shv {
namespace {

using RegisterFn = void (*)(HMODULE module, ScriptFn main);
using UnregisterFn = void (*)(HMODULE module);
using WaitFn = void (*)(DWORD ms);
using InitFn = void (*)(uint64_t hash);
using PushFn = void (*)(uint64_t value);
using CallFn = uint64_t *(*)();

// ViceHook (the GTA VI script hook LarpCity hosts .asi plugins with) exports
// ScriptHookV's functions with plain C names. Checked against ViceHook 0.3.2
// (GTA VI 1.0.2.1 under LarpCity 1.3.0).
RegisterFn g_register;
UnregisterFn g_unregister;
WaitFn g_wait;
InitFn g_init;
PushFn g_push;
CallFn g_call;

template <typename F>
F export_fn(HMODULE module, const char *name) {
    return reinterpret_cast<F>(reinterpret_cast<void *>(GetProcAddress(module, name)));
}

bool resolve() {
    if (g_register) return true;
    // the plugin host loads us, so ViceHook.dll is already in the process
    HMODULE hook = GetModuleHandleA("ViceHook.dll");
    if (!hook) {
        fpvlog::write("ViceHook.dll not loaded: install it in LarpCity's mods folder");
        return false;
    }
    g_register = export_fn<RegisterFn>(hook, "scriptRegister");
    g_unregister = export_fn<UnregisterFn>(hook, "scriptUnregister");
    g_wait = export_fn<WaitFn>(hook, "scriptWait");
    g_init = export_fn<InitFn>(hook, "nativeInit");
    g_push = export_fn<PushFn>(hook, "nativePush64");
    g_call = export_fn<CallFn>(hook, "nativeCall");
    if (!g_register || !g_unregister || !g_wait || !g_init || !g_push || !g_call) {
        fpvlog::write("ViceHook.dll is missing an export (register=%p wait=%p init=%p push=%p call=%p)",
                      (void *)g_register, (void *)g_wait, (void *)g_init, (void *)g_push,
                      (void *)g_call);
        g_register = nullptr;
        return false;
    }
    return true;
}

}  // namespace

bool register_script(HMODULE module, ScriptFn main) {
    if (!resolve()) return false;
    g_register(module, main);
    fpvlog::write("script registered with ViceHook");
    return true;
}

void unregister_script(HMODULE module) {
    if (g_unregister) g_unregister(module);
}

// Each module has its own copy of these pointers, and the core never calls
// register_script (the loader owns the script), so resolve on first use.
void wait(DWORD ms) {
    if (!g_wait) resolve();
    g_wait(ms);
}
void native_init(uint64_t hash) {
    if (!g_init) resolve();
    g_init(hash);
}
void native_push(uint64_t value) { g_push(value); }

void missing_native(const void *site) {
    static const void *logged[64];
    for (const void *&l : logged) {
        if (l == site) return;
        if (!l) {
            l = site;
            fpvlog::write("a native with no GTA VI hash yet was skipped (called from %p)", site);
            return;
        }
    }
}
uint64_t *native_call() { return g_call(); }

}  // namespace shv
