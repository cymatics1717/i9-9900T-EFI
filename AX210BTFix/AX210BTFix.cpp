/* SPDX-License-Identifier: MIT
 *
 * Minimal Lilu plugin for Intel AX210 (8087:0032) onboard Bluetooth on
 * macOS Sequoia 15.8.5 (24H350) and macOS Tahoe 26.7.5 (25G450).
 *
 * Root cause fixed:
 *   1. LE Scan Own_Address_Type -> Public (0x00) for both HCI_OP_LE_SET_SCAN_PARAM
 *      (0x200B, cmdId 0xab) and HCI_OP_LE_SET_EXT_SCAN_PARAM (0x2041, cmdId 0xd7).
 *      bluetoothd starts LE scanning with Own_Address_Type = 1 (Random) before a
 *      valid random address is programmed into the Intel AX210 controller, causing
 *      AX210 to return HCI 0x12 (Invalid HCI Command Parameters = OI_STATUS 718),
 *      which triggers "Scan stopped improperly with result 718 -- restart" and an
 *      infinite bluetoothd crash/restart loop.
 *   2. Force g_useAdvSetRandomAddr = 1 so extended advertising (0x2039) sends
 *      HCI 0x2035 (LE Set Advertising Set Random Address) when chipset <= 3
 *      (THIRD_PARTY_DONGLE), avoiding STATUS 718 on extended advertising.
 *
 * Architecture:
 *   - Single _cs_validate_page hook matching only /usr/sbin/bluetoothd.
 *   - ZERO IOUSBHostFamily hooks (completely avoids the XHCI freeze/deadlock
 *     caused by IntelBTPatcher.kext on macOS Sequoia/Tahoe).
 *   - Works with SIP enabled (csr-active-config = 00000000).
 *   - Boot-args: -ax210btoff (disable plugin), -ax210btadvoff (disable patch #2).
 */
#include <Headers/plugin_start.hpp>
#include <Headers/kern_api.hpp>
#include <Headers/kern_patcher.hpp>
#include <Headers/kern_mach.hpp>
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <sys/vnode.h>
#include <string.h>

static mach_vm_address_t g_orig_cs_validate = 0;
static bool g_adv_enabled = true;
static volatile uint64_t g_scan1_count = 0;
static volatile uint64_t g_scan2_ext_count = 0;
static volatile uint64_t g_scan2_leg_count = 0;
static volatile uint64_t g_adv_setaddr_count = 0;

/* ==================== macOS Sequoia 15.8.5 (24H350, x86_64) ==================== */

/* 0x1001f280d (pageOff 0x80d, count=1): movzbl -0x50(%rbp), %eax -> xorl %eax, %eax; nop; nop */
static const uint8_t kSeqScan1Find[16] = {
    0x0f, 0xb6, 0x45, 0xb0, 0x80, 0x3d, 0xde, 0xd7, 0x86, 0x00, 0x00, 0x0f, 0x84, 0xc8, 0x00, 0x00
};
static const uint8_t kSeqScan1Repl[16] = {
    0x31, 0xc0, 0x90, 0x90, 0x80, 0x3d, 0xde, 0xd7, 0x86, 0x00, 0x00, 0x0f, 0x84, 0xc8, 0x00, 0x00
};

/* 0x1001f2ee0 (pageOff 0xee0, count=1): movzbl -0x30(%rbp), %edx -> xorl %edx, %edx; nop; nop */
static const uint8_t kSeqScan2ExtFind[16] = {
    0x0f, 0xb6, 0x55, 0xd0, 0x0f, 0xb6, 0x0d, 0xea, 0xd0, 0x86, 0x00, 0x4c, 0x8d, 0x55, 0xda, 0x4c
};
static const uint8_t kSeqScan2ExtRepl[16] = {
    0x31, 0xd2, 0x90, 0x90, 0x0f, 0xb6, 0x0d, 0xea, 0xd0, 0x86, 0x00, 0x4c, 0x8d, 0x55, 0xda, 0x4c
};

/* 0x1001f2fc6 (pageOff 0xfc6, count=1): movzbl -0x30(%rbp), %r9d -> xorl %r9d, %r9d; nop; nop */
static const uint8_t kSeqScan2LegFind[16] = {
    0x44, 0x0f, 0xb6, 0x4d, 0xd0, 0x44, 0x0f, 0xb6, 0x15, 0x02, 0xd0, 0x86, 0x00, 0x48, 0x83, 0xec
};
static const uint8_t kSeqScan2LegRepl[16] = {
    0x45, 0x31, 0xc9, 0x90, 0x90, 0x44, 0x0f, 0xb6, 0x15, 0x02, 0xd0, 0x86, 0x00, 0x48, 0x83, 0xec
};

/* 0x1001c826b (pageOff 0x26b, count=1): movb %dil, 0x87cb7a(%rip) -> movb $1, 0x87cb7a(%rip) */
static const uint8_t kSeqAdvSetAddrFind[13] = {
    0x55, 0x48, 0x89, 0xe5, 0x40, 0x88, 0x3d, 0x7a, 0xcb, 0x87, 0x00, 0x5d, 0xc3
};
static const uint8_t kSeqAdvSetAddrRepl[13] = {
    0x55, 0x48, 0x89, 0xe5, 0xc6, 0x05, 0x7a, 0xcb, 0x87, 0x00, 0x01, 0x5d, 0xc3
};

/* ==================== macOS Tahoe 26.7.5 (25G450, x86_64) ==================== */

/* 0x10022438c (pageOff 0x38c, count=1): movzbl -0x54(%rbp), %eax -> xorl %eax, %eax; nop; nop */
static const uint8_t kTahScan1Find[16] = {
    0x0f, 0xb6, 0x45, 0xac, 0x84, 0xc9, 0x74, 0x70, 0x4c, 0x8d, 0x55, 0xba, 0x4c, 0x8d, 0x5d, 0xb4
};
static const uint8_t kTahScan1Repl[16] = {
    0x31, 0xc0, 0x90, 0x90, 0x84, 0xc9, 0x74, 0x70, 0x4c, 0x8d, 0x55, 0xba, 0x4c, 0x8d, 0x5d, 0xb4
};

/* 0x100224a70 (pageOff 0xa70, count=1): movzbl -0x30(%rbp), %edx -> xorl %edx, %edx; nop; nop */
static const uint8_t kTahScan2ExtFind[16] = {
    0x0f, 0xb6, 0x55, 0xd0, 0x0f, 0xb6, 0x0d, 0x22, 0x4a, 0x91, 0x00, 0x4c, 0x8d, 0x55, 0xda, 0x4c
};
static const uint8_t kTahScan2ExtRepl[16] = {
    0x31, 0xd2, 0x90, 0x90, 0x0f, 0xb6, 0x0d, 0x22, 0x4a, 0x91, 0x00, 0x4c, 0x8d, 0x55, 0xda, 0x4c
};

/* 0x100224b0d (pageOff 0xb0d, count=1): movzbl -0x30(%rbp), %r9d -> xorl %r9d, %r9d; nop; nop */
static const uint8_t kTahScan2LegFind[16] = {
    0x44, 0x0f, 0xb6, 0x4d, 0xd0, 0x44, 0x0f, 0xb6, 0x15, 0x83, 0x49, 0x91, 0x00, 0x48, 0x83, 0xec
};
static const uint8_t kTahScan2LegRepl[16] = {
    0x45, 0x31, 0xc9, 0x90, 0x90, 0x44, 0x0f, 0xb6, 0x15, 0x83, 0x49, 0x91, 0x00, 0x48, 0x83, 0xec
};

/* 0x1001f8180 (pageOff 0x180, count=1): movb %dil, 0x925b85(%rip) -> movb $1, 0x925b85(%rip) */
static const uint8_t kTahAdvSetAddrFind[13] = {
    0x55, 0x48, 0x89, 0xe5, 0x40, 0x88, 0x3d, 0x85, 0x5b, 0x92, 0x00, 0x5d, 0xc3
};
static const uint8_t kTahAdvSetAddrRepl[13] = {
    0x55, 0x48, 0x89, 0xe5, 0xc6, 0x05, 0x85, 0x5b, 0x92, 0x00, 0x01, 0x5d, 0xc3
};

struct PagePatch {
    uint16_t pageOff;
    const uint8_t *find;
    const uint8_t *repl;
    uint16_t size;
    bool advOnly;
    volatile uint64_t *count;
    const char *prop;
    const char *name;
};

static const PagePatch kSequoiaPatches[] = {
    { 0x80d, kSeqScan1Find,      kSeqScan1Repl,      sizeof(kSeqScan1Find),      false, &g_scan1_count,       "ax210bt-scan1",       "Seq-LEScan1-Public" },
    { 0xee0, kSeqScan2ExtFind,   kSeqScan2ExtRepl,   sizeof(kSeqScan2ExtFind),   false, &g_scan2_ext_count,   "ax210bt-scan2-ext",   "Seq-LEScan2Ext-Public" },
    { 0xfc6, kSeqScan2LegFind,   kSeqScan2LegRepl,   sizeof(kSeqScan2LegFind),   false, &g_scan2_leg_count,   "ax210bt-scan2-leg",   "Seq-LEScan2Leg-Public" },
    { 0x26b, kSeqAdvSetAddrFind, kSeqAdvSetAddrRepl, sizeof(kSeqAdvSetAddrFind), true,  &g_adv_setaddr_count, "ax210bt-adv-setaddr", "Seq-useAdvSetRandomAddr" },
};

static const PagePatch kTahoePatches[] = {
    { 0x38c, kTahScan1Find,      kTahScan1Repl,      sizeof(kTahScan1Find),      false, &g_scan1_count,       "ax210bt-scan1",       "Tah-LEScan1-Public" },
    { 0xa70, kTahScan2ExtFind,   kTahScan2ExtRepl,   sizeof(kTahScan2ExtFind),   false, &g_scan2_ext_count,   "ax210bt-scan2-ext",   "Tah-LEScan2Ext-Public" },
    { 0xb0d, kTahScan2LegFind,   kTahScan2LegRepl,   sizeof(kTahScan2LegFind),   false, &g_scan2_leg_count,   "ax210bt-scan2-leg",   "Tah-LEScan2Leg-Public" },
    { 0x180, kTahAdvSetAddrFind, kTahAdvSetAddrRepl, sizeof(kTahAdvSetAddrFind), true,  &g_adv_setaddr_count, "ax210bt-adv-setaddr", "Tah-useAdvSetRandomAddr" },
};

static const PagePatch *g_active_patches = nullptr;
static size_t g_active_patch_count = 0;

static void setPlatformProp(const char *key, uint64_t val) {
    IORegistryEntry *platform = IOService::getPlatform();
    if (platform != nullptr)
        platform->setProperty(key, val, 32);
}

static void onCsValidatePage(vnode_t vp, memory_object_t pager, memory_object_offset_t offset,
                             const void *data, int *validated_p, int *tainted_p, int *nx_p) {
    FunctionCast(onCsValidatePage, g_orig_cs_validate)(vp, pager, offset, data, validated_p, tainted_p, nx_p);

    if (vp == nullptr || data == nullptr || g_active_patches == nullptr)
        return;

    const uint8_t *p = static_cast<const uint8_t *>(data);
    bool anyMatch = false;
    for (size_t i = 0; i < g_active_patch_count; i++) {
        const PagePatch &pp = g_active_patches[i];
        if (pp.advOnly && !g_adv_enabled)
            continue;
        if (p[pp.pageOff] == pp.find[0] && memcmp(p + pp.pageOff, pp.find, pp.size) == 0) {
            anyMatch = true;
            break;
        }
    }
    if (!anyMatch)
        return;

    char path[64];
    memset(path, 0, sizeof(path));
    int len = sizeof(path);
    if (vn_getpath(vp, path, &len) != 0 || strcmp(path, "/usr/sbin/bluetoothd") != 0)
        return;

    if (MachInfo::setKernelWriting(true, KernelPatcher::kernelWriteLock) == KERN_SUCCESS) {
        for (size_t i = 0; i < g_active_patch_count; i++) {
            const PagePatch &pp = g_active_patches[i];
            if (pp.advOnly && !g_adv_enabled)
                continue;
            if (p[pp.pageOff] == pp.find[0] && memcmp(p + pp.pageOff, pp.find, pp.size) == 0) {
                memcpy(const_cast<uint8_t *>(p + pp.pageOff), pp.repl, pp.size);
                uint64_t n = __sync_add_and_fetch(pp.count, 1);
                setPlatformProp(pp.prop, n);
                SYSLOG("ax210bt", "patched bluetoothd %s (count=%llu, off=0x%llx)",
                       pp.name, static_cast<unsigned long long>(n), static_cast<unsigned long long>(offset));
            }
        }
        MachInfo::setKernelWriting(false, KernelPatcher::kernelWriteLock);
    } else {
        SYSLOG("ax210bt", "setKernelWriting failed for bluetoothd page");
    }
}

static void onPatcherLoad(void *, KernelPatcher &patcher) {
    setPlatformProp("ax210bt-started", 1);
    KernelPatcher::RouteRequest route {
        "_cs_validate_page",
        onCsValidatePage,
        g_orig_cs_validate
    };
    if (patcher.routeMultipleLong(KernelPatcher::KernelID, &route, 1)) {
        setPlatformProp("ax210bt-pagehook", 1);
        SYSLOG("ax210bt", "hooked _cs_validate_page cleanly");
    } else {
        setPlatformProp("ax210bt-pagehook", 0);
        SYSLOG("ax210bt", "failed to hook _cs_validate_page");
        patcher.clearError();
    }
}

static const char *bootargOff[]   = { "-ax210btoff" };
static const char *bootargDebug[] = { "-ax210btdbg" };
static const char *bootargBeta[]  = { "-ax210btbeta" };

static void pluginStart() {
    g_adv_enabled = !checkKernelArgument("-ax210btadvoff");
    if (getKernelVersion() == KernelVersion::Sequoia) {
        g_active_patches = kSequoiaPatches;
        g_active_patch_count = arrsize(kSequoiaPatches);
    } else if (getKernelVersion() == KernelVersion::Tahoe) {
        g_active_patches = kTahoePatches;
        g_active_patch_count = arrsize(kTahoePatches);
    }
    setPlatformProp("ax210bt-loaded", 1);
    setPlatformProp("ax210bt-adv-enabled", g_adv_enabled ? 1 : 0);
    setPlatformProp("ax210bt-kernel", static_cast<uint64_t>(getKernelVersion()));
    lilu.onPatcherLoadForce(onPatcherLoad, nullptr);
}

PluginConfiguration ADDPR(config) = {
    xStringify(PRODUCT_NAME),
    parseModuleVersion(xStringify(MODULE_VERSION)),
    LiluAPI::AllowNormal,
    bootargOff,
    arrsize(bootargOff),
    bootargDebug,
    arrsize(bootargDebug),
    bootargBeta,
    arrsize(bootargBeta),
    KernelVersion::Sequoia,
    KernelVersion::Tahoe,
    pluginStart
};
