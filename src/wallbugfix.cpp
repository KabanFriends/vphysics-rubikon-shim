// gmsv_wallbugfix: replaces GMod's CGameMovement::ClipVelocity in server_srv.so
// with the version TF2 runs at its default sv_wallbug 0. Load it with
// require("wallbugfix") from server Lua.
//
// GMod's ClipVelocity is the Source SDK 2013 original. It removes the velocity
// component along the surface normal even when the player is moving away, and
// leaves the player exactly touching the surface. TF2's version removes only
// the part moving into the surface and adds a DIST_EPSILON push away from it.
// With Rubikon and the original, players stick to prop sides instead of
// sliding along them.

#include <link.h>
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define EXPORT extern "C" __attribute__((visibility("default")))

namespace {

struct Vector {
    float x, y, z;
};

float Dot(const Vector &a, const Vector &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

constexpr float DIST_EPSILON = 0.03125f;

// int CGameMovement::ClipVelocity(Vector &in, Vector &normal, Vector &out, float overbounce)
int ClipVelocity(void * /*self*/, const Vector &in, const Vector &normal, Vector &out, float overbounce) {
    int blocked = 0;
    if (normal.z > 0) blocked |= 1;   // floor
    if (normal.z == 0) blocked |= 2;  // step or wall

    float backoff = Dot(in, normal) * overbounce;
    float push = DIST_EPSILON + (backoff < 0 ? -backoff : 0);
    Vector result = {in.x + normal.x * push, in.y + normal.y * push, in.z + normal.z * push};

    float adjust = Dot(result, normal);
    if (adjust < 0) {
        result.x -= normal.x * adjust;
        result.y -= normal.y * adjust;
        result.z -= normal.z * adjust;
    }
    out = result;  // in and out may alias
    return blocked;
}

// The start of GMod's ClipVelocity on the dev branch (x86-64, GCC build). It
// holds no relocated addresses, so it matches at any load address.
const uint8_t kSignature[] = {
    0x48, 0x89, 0xd0, 0x0f, 0x28, 0xd0, 0x66, 0x0f, 0xef, 0xc0, 0x48, 0x89, 0xca, 0xf3, 0x0f, 0x10,
    0x48, 0x08, 0xb9, 0x01, 0x00, 0x00, 0x00, 0x0f, 0x2f, 0xc8, 0x77, 0x12, 0x31, 0xc9, 0x0f, 0x2e,
    0xc8, 0xbf, 0x00, 0x00, 0x00, 0x00, 0x0f, 0x9b, 0xc1, 0x0f, 0x45, 0xcf, 0x01, 0xc9,
};

struct Search {
    uint8_t *match;
    int matches;
};

int ScanServer(dl_phdr_info *info, size_t, void *data) {
    const char *slash = strrchr(info->dlpi_name, '/');
    if (strcmp(slash ? slash + 1 : info->dlpi_name, "server_srv.so") != 0) return 0;
    auto *search = static_cast<Search *>(data);
    for (int i = 0; i < info->dlpi_phnum; ++i) {
        const ElfW(Phdr) &ph = info->dlpi_phdr[i];
        if (ph.p_type != PT_LOAD || !(ph.p_flags & PF_X)) continue;
        uint8_t *begin = reinterpret_cast<uint8_t *>(info->dlpi_addr + ph.p_vaddr);
        uint8_t *end = begin + ph.p_memsz - sizeof kSignature;
        for (uint8_t *p = begin; p <= end; ++p) {
            if (memcmp(p, kSignature, sizeof kSignature) == 0) {
                search->match = p;
                ++search->matches;
            }
        }
    }
    return 1;
}

using MsgFn = void (*)(const char *, ...);

// tier0 is loaded RTLD_LOCAL, so Msg is not in the global scope.
MsgFn FindMsg() {
    static const char *const kTier0[] = {"libtier0_srv.so", "libtier0.so"};
    for (const char *lib : kTier0) {
        if (void *tier0 = dlopen(lib, RTLD_NOW | RTLD_NOLOAD)) {
            if (void *msg = dlsym(tier0, "Msg")) return reinterpret_cast<MsgFn>(msg);
        }
    }
    return nullptr;
}

void Log(const char *fmt, const char *arg = "") {
    static MsgFn msg = FindMsg();
    if (msg) {
        msg(fmt, arg);
    } else {
        printf(fmt, arg);
        fflush(stdout);
    }
}

constexpr size_t kPatchSize = 12;  // movabs rax, imm64; jmp rax
uint8_t *g_target;
uint8_t g_original[kPatchSize];

bool Write(uint8_t *at, const uint8_t *bytes, size_t len) {
    long page = sysconf(_SC_PAGESIZE);
    uintptr_t first = reinterpret_cast<uintptr_t>(at) & ~uintptr_t(page - 1);
    size_t span = reinterpret_cast<uintptr_t>(at) + len - first;
    if (mprotect(reinterpret_cast<void *>(first), span, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) return false;
    memcpy(at, bytes, len);
    mprotect(reinterpret_cast<void *>(first), span, PROT_READ | PROT_EXEC);
    __builtin___clear_cache(reinterpret_cast<char *>(at), reinterpret_cast<char *>(at + len));
    return true;
}

}  // namespace

EXPORT int gmod13_open(void *) {
    if (g_target) return 0;
    Search search{};
    dl_iterate_phdr(ScanServer, &search);
    if (search.matches != 1) {
        Log("[wallbugfix] ClipVelocity not found exactly once in server_srv.so (%s); not patching\n",
            search.matches ? "several matches" : "no match");
        return 0;
    }

    uint8_t jump[kPatchSize] = {0x48, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xe0};
    uintptr_t replacement = reinterpret_cast<uintptr_t>(&ClipVelocity);
    memcpy(jump + 2, &replacement, sizeof replacement);
    memcpy(g_original, search.match, kPatchSize);
    if (!Write(search.match, jump, kPatchSize)) {
        Log("[wallbugfix] mprotect failed; not patching\n");
        return 0;
    }
    g_target = search.match;
    Log("[wallbugfix] ClipVelocity replaced with TF2's sv_wallbug 0 behavior\n");
    return 0;
}

EXPORT int gmod13_close(void *) {
    if (g_target && Write(g_target, g_original, kPatchSize)) {
        g_target = nullptr;
        Log("[wallbugfix] original ClipVelocity restored\n");
    }
    return 0;
}
