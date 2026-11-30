// The Metal rig's stand-in for the effect's linked-in EffectMain: loads the BUILT plug-in bundle's binary
// (build/plugins/<name>.plugin/Contents/MacOS/<name>, path given at build time as MRD_FX_PLUGIN) and forwards
// to its real EffectMain, so the rig tests the shipped binary — registration, aegl dispatch, the effect, its
// embedded Metal source — not a re-linked copy. Test-only.
#include <dlfcn.h>

#include <cstdio>
#include <cstdlib>

#include "aegl/aegl.h"

#ifndef MRD_FX_PLUGIN
#error "MRD_FX_PLUGIN (the plug-in binary's path) must be defined"
#endif

extern "C" PF_Err EffectMain(PF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data, PF_ParamDef* params[],
                             PF_LayerDef* output, void* extra) {
    using Fn = PF_Err (*)(PF_Cmd, PF_InData*, PF_OutData*, PF_ParamDef*[], PF_LayerDef*, void*);
    static const Fn fn = [] {
        void* h = dlopen(MRD_FX_PLUGIN, RTLD_NOW | RTLD_LOCAL);
        if (!h) {
            std::fprintf(stderr, "fx_loader: dlopen(%s) failed: %s\n", MRD_FX_PLUGIN, dlerror());
            std::exit(2);
        }
        void* sym = dlsym(h, "EffectMain");
        if (!sym) {
            std::fprintf(stderr, "fx_loader: no EffectMain in %s\n", MRD_FX_PLUGIN);
            std::exit(2);
        }
        return reinterpret_cast<Fn>(sym);
    }();
    return fn(cmd, in_data, out_data, params, output, extra);
}
