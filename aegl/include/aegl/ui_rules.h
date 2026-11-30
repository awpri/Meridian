// aegl: manifest-driven "enabled when" rules for the Effect Controls window — host-independent (no After Effects header).
//
// effect.toml: a param may carry
//     enabled_when = { param = "depth_source", in = [1, 2] }          # one condition
//     enabled_when = [ { param = "a", in = [2] }, { param = "b", not_in = [1] } ]   # all must hold
// where `param` is a popup (values 1..n) or checkbox (0 / 1) param. tools/gen.py turns that into a UiRule table
// (UiRule::target = the AE index of the param to grey out, UiCond::param = the AE index of the controlling param,
// UiCond::allowed = a bit set of the controlling values that keep the target ENABLED) and marks every controlling
// param PF_ParamFlag_SUPERVISE. aegl::DispatchMain answers PF_Cmd_UPDATE_PARAMS_UI (the Effect Controls window
// opened, the time moved) and PF_Cmd_USER_CHANGED_PARAM (a supervised param changed) by greying out / re-enabling the
// targets with PF_UpdateParamUI. The rules are cosmetic: no value is touched, nothing is saved in a project, an old
// project simply gets the rules applied when its Effect Controls open.
#pragma once

#include <cstdint>

namespace aegl {

inline constexpr int kMaxUiConds = 4;     // conditions per rule (all must hold)
inline constexpr int kMaxUiValue = 31;    // largest controlling value a UiCond::allowed mask can hold

struct UiCond {
    short param;        // AE param index (1-based) of the controlling popup / checkbox
    uint32_t allowed;   // bit v set: the target stays enabled while that param's value is v
};

struct UiRule {
    short target;       // AE param index (1-based) of the param to enable / disable
    short n;            // conditions used
    UiCond cond[kMaxUiConds];
};

// True when `rule`'s target is enabled. value_of(param_index) -> the controlling param's current value, or a negative
// number when it cannot be read (an unreadable condition never greys out a param).
template <class ValueOf>
inline bool UiRuleEnabled(const UiRule& rule, ValueOf&& value_of) {
    const int n = rule.n < 0 ? 0 : (rule.n > kMaxUiConds ? kMaxUiConds : rule.n);
    for (int i = 0; i < n; ++i) {
        const int v = (int)value_of((int)rule.cond[i].param);
        if (v < 0) continue;
        if (v > kMaxUiValue || !((rule.cond[i].allowed >> v) & 1u)) return false;
    }
    return true;
}

}  // namespace aegl
