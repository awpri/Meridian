// aegl: the gradient-stops control for builds without a host UI — the Linux
// verification rig (tests/host): the mock host never sends PF_Cmd_EVENT and
// DrawBot is not part of what it fakes. The real implementation is
// stops_ui.cpp; the interaction model it drives (mrd/gradbar.h) is tested in
// mrdtest on every platform.
#include "aegl_internal.h"

namespace aegl {

PF_Err StopsUiEvent(const EffectDesc&, PF_InData*, PF_OutData*, PF_ParamDef* [], PF_EventExtra*) {
    return PF_Err_NONE;
}

}  // namespace aegl
