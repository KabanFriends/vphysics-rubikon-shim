// Installed as bin/linux64/vphysics_srv.so on GMod's dev branch. Supplies the two
// symbols TF2's vphysics_rubikon.so imports that GMod's libtier0_srv.so lacks,
// then loads Rubikon from the same directory and forwards CreateInterface to it.
//
// The shim must depend on libc alone. It promotes itself to the global scope,
// and that promotes its dependencies too. Rubikon carries a static libstdc++
// whose exported __once_proxy reads Rubikon's private call_once state; a
// global libstdc++.so.6 (pulled in by libtier0_srv.so) would interpose its own
// __once_proxy, and std::call_once in Rubikon's threads would jump to null.

#include <dlfcn.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define EXPORT extern "C" __attribute__((visibility("default")))

// install.sh greps for this to tell the shim apart from GMod's IVP vphysics_srv.so.
#define TAG "[rubikon-shim] "

namespace {

using MsgFn = void (*)(const char *fmt, ...);

void Print(const char *name, const char *fmt, const char *arg) {
    void *tier0 = dlopen("libtier0_srv.so", RTLD_NOW | RTLD_NOLOAD);
    auto print = tier0 ? reinterpret_cast<MsgFn>(dlsym(tier0, name)) : nullptr;
    if (print) {
        print(fmt, arg);
    } else {
        fprintf(stderr, fmt, arg);
    }
}

void Msg(const char *fmt, const char *arg) { Print("Msg", fmt, arg); }
void Warning(const char *fmt, const char *arg = "") { Print("Warning", fmt, arg); }

}  // namespace

// TF2 links with -Wl,--wrap=fopen,--wrap=open so its tier0 can fix path case; GMod needs no fix-up.
EXPORT FILE *__wrap_fopen(const char *path, const char *mode) { return fopen(path, mode); }

EXPORT int __wrap_open(const char *path, int flags, ...) {
    mode_t mode = 0;
    if (flags & (O_CREAT | O_TMPFILE)) {
        va_list ap;
        va_start(ap, flags);
        mode = va_arg(ap, mode_t);
        va_end(ap);
    }
    return open(path, flags, mode);
}

namespace {

using CreateInterfaceFn = void *(*)(const char *name, int *returnCode);

CreateInterfaceFn LoadRubikon() {
    Dl_info self;
    if (!dladdr(reinterpret_cast<void *>(&LoadRubikon), &self)) {
        Warning(TAG "dladdr failed\n");
        return nullptr;
    }
    // The engine opened us RTLD_LOCAL, and Rubikon resolves its imports from the
    // global scope plus its own dependencies. Promote ourselves so the two
    // wrappers above are visible to it.
    if (!dlopen(self.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_GLOBAL)) {
        Warning(TAG "%s\n", dlerror());
        return nullptr;
    }

    const char *slash = strrchr(self.dli_fname, '/');
    int dirLen = slash ? int(slash - self.dli_fname) : 1;
    const char *dir = slash ? self.dli_fname : ".";
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%.*s/vphysics_rubikon.so", dirLen, dir);

    void *rubikon = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!rubikon) {
        Warning(TAG "%s\n", dlerror());
        return nullptr;
    }
    auto create = reinterpret_cast<CreateInterfaceFn>(dlsym(rubikon, "CreateInterface"));
    if (!create) {
        Warning(TAG "%s\n", dlerror());
        return nullptr;
    }
    Msg(TAG "loaded %s\n", path);
    return create;
}

}  // namespace

namespace {

// The engine calls CreateInterface from its main thread only, and a
// function-local static would need libstdc++'s __cxa_guard_acquire.
bool g_loaded;
CreateInterfaceFn g_rubikonCreateInterface;

}  // namespace

EXPORT void *CreateInterface(const char *name, int *returnCode) {
    if (!g_loaded) {
        g_rubikonCreateInterface = LoadRubikon();
        g_loaded = true;
    }
    if (!g_rubikonCreateInterface) {
        if (returnCode) *returnCode = 1;  // IFACE_FAILED
        return nullptr;
    }
    return g_rubikonCreateInterface(name, returnCode);
}
