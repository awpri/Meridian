#!/usr/bin/env python3
"""Meridian effect generator (INF-01).

Reads suite.toml + one effect.toml and emits into an output directory:
  pipl.r           - PiPL resource (Rez on mac, cl /EP + PiPLtool on win)
  effect_gen.h     - names/version/flags constants + param table + param enum.
                     Every PiPL literal is re-asserted against real SDK enums via
                     static_assert, so generator drift = compile error.
  registration.cpp - EffectMain + PluginDataEntryFunction2 exports
  effect.cmake     - variables consumed by mrd_add_effect()

Also validates: match-name uniqueness across effects/, display name <= 47 chars,
category in the approved list, param count/type sanity.

Python >= 3.11 (tomllib). Stdlib only.
"""
import argparse
import pathlib
import re
import sys
import tomllib

# --- Flag bit tables -----------------------------------------------------------
# Verified against Headers/AE_Effect.h in the AE 25.6 SDK (the current SDK for
# AE 2026). The generated header static_asserts these against the real enums, so
# a wrong entry here fails the C++ build rather than corrupting a PiPL.
OUT1 = {
    "WIDE_TIME_INPUT": 1 << 1,          # AE_Effect.h:944
    "NON_PARAM_VARY": 1 << 2,           # :945
    "USE_OUTPUT_EXTENT": 1 << 6,        # :949
    "I_EXPAND_BUFFER": 1 << 9,          # :952
    "PIX_INDEPENDENT": 1 << 10,         # :953
    "CUSTOM_UI": 1 << 15,               # :958 — custom Effect Controls UI (gradient_stops params)
    "DEEP_COLOR_AWARE": 1 << 25,        # :968
    "SEND_UPDATE_PARAMS_UI": 1 << 26,   # :969
}
OUT2 = {
    "SUPPORTS_SMART_RENDER": 1 << 10,               # AE_Effect.h:992
    "FLOAT_COLOR_AWARE": 1 << 12,                   # :994
    "AUTOMATIC_WIDE_TIME_INPUT": 1 << 17,           # :999
    "I_MIX_GUID_DEPENDENCIES": 1 << 21,             # :1003 — REQUIRED to call GuidMixInPtr
    "SUPPORTS_GPU_RENDER_F32": 1 << 25,             # :1007
    "SUPPORTS_THREADED_RENDERING": 1 << 27,         # :1009
    "MUTABLE_RENDER_SEQUENCE_DATA_SLOWER": 1 << 28, # :1010
    "SUPPORTS_DIRECTX_RENDERING": 1 << 29,          # :1011
}
STAGES = {"develop": 0, "alpha": 1, "beta": 2, "release": 3}  # PF_Stage_* order, AE_Effect.h:172
ARCHETYPES = {"point", "neighborhood", "bounds_growing", "generator", "two_input",
              "two_input_neighborhood", "time", "warp"}
MAX_NAME_LEN = 47          # PiPL Name limit
MAX_PARAMS = 63            # aegl::Recipe::kMaxParams - 1 (index 0 = input layer)
MAX_PARAM_NAME_LEN = 31    # PF_MAX_EFFECT_PARAM_NAME_LEN
MAX_STOP_PARAMS = 2        # aegl::kMaxStopParams: gradient_stops params per effect
MAX_GRADIENT_STOPS = 16    # mrd::kMaxGradStops
DEFAULT_STOPS_UI_HEIGHT = 72
MAX_UI_CONDS = 4           # aegl::kMaxUiConds: `enabled_when` conditions per param (all must hold)
MAX_UI_VALUE = 31          # aegl::kMaxUiValue: largest controlling value a rule's bit mask can hold
# The wipe edge block (aegl/wipe_effect.h WipeEdgeSlot order — tools/test_gen_rules.py pins the two together): the
# reserved param ids a wipe appends for its border band, glow, timing gradient, direction and auto transition, and the
# type each must have. effect_gen.h gets their AE indices as `kWipeEdgeIdx` (0 = absent).
WIPE_EDGE = [
    ("transition_dir", "popup"), ("auto_transition", "checkbox"),
    ("grad_add", "float"), ("grad_angle", "angle"),
    ("border_width", "float"), ("border_color", "color"), ("border_opacity", "float"),
    ("border_softness", "float"), ("border_shift", "float"),
    ("glow_amount", "float"), ("glow_width", "float"), ("glow_width_r", "float"), ("glow_width_g", "float"),
    ("glow_width_b", "float"), ("glow_color", "color"), ("glow_noise", "float"), ("glow_noise_freq", "float"),
    ("glow_noise_speed", "float"),
]
WIPE_EDGE_IDS = [i for i, _ in WIPE_EDGE]
# Parts that come all together or not at all.
WIPE_EDGE_PARTS = {
    "core": ["transition_dir", "auto_transition"],
    "gradient": ["grad_add", "grad_angle"],
    "border": ["border_width", "border_color", "border_opacity", "border_softness", "border_shift"],
    "glow": ["glow_amount", "glow_width", "glow_width_r", "glow_width_g", "glow_width_b", "glow_color", "glow_noise",
             "glow_noise_freq", "glow_noise_speed"],
}


def pack_version(major, minor, bug, stage, build):
    """Mirror of PF_VERSION() bit layout (AE_Effect.h:122-144); re-asserted in C++."""
    if not (0 <= major <= 127 and 0 <= minor <= 15 and 0 <= bug <= 15 and 0 <= build <= 511):
        die(f"version out of range: {major}.{minor}.{bug} build {build}")
    vers_high, vers_low = major >> 3, major & 0x7
    return (vers_high << 26) | (vers_low << 19) | (minor << 15) | (bug << 11) | (STAGES[stage] << 9) | build


def die(msg):
    print(f"gen.py: error: {msg}", file=sys.stderr)
    sys.exit(1)


def cpp_str(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def ident(s):
    return "".join(p.capitalize() for p in re.split(r"[^A-Za-z0-9]+", s) if p)


def load_toml(path):
    with open(path, "rb") as f:
        return tomllib.load(f)


def has_stops_param(fx):
    return any(p["type"] == "gradient_stops" for p in fx.get("params", []))


def ui_rules(fx):
    """The manifest's `enabled_when` rules, validated: ([(target_idx, [(controller_idx, mask), ...]), ...], {controller ids}).

    A param may carry `enabled_when = { param = "<id>", in = [...] }` (or `not_in`), or an array of such tables (all must
    hold). `param` is a popup (values 1..items) or a checkbox (0 / 1); the target is greyed out in the Effect Controls
    window while a condition fails. AE indices are 1-based (0 = the input layer)."""
    params = fx.get("params", [])
    index = {p["id"]: i + 1 for i, p in enumerate(params)}
    by_id = {p["id"]: p for p in params}
    rules, controllers = [], set()
    for p in params:
        if "enabled_when" not in p:
            continue
        where = f"param {p['id']!r}: enabled_when"
        if p["type"] in ("gradient_stops", "group", "group_end"):
            die(f"{where} is not supported on a {p['type']} param")
        conds = p["enabled_when"]
        if isinstance(conds, dict):
            conds = [conds]
        if not isinstance(conds, list) or not (1 <= len(conds) <= MAX_UI_CONDS):
            die(f"{where} must be a table or a list of 1..{MAX_UI_CONDS} tables {{ param = ..., in = [...] }}")
        out = []
        for c in conds:
            if not isinstance(c, dict) or "param" not in c or sum(k in c for k in ("in", "not_in")) != 1 \
                    or not set(c) <= {"param", "in", "not_in"}:
                die(f"{where}: each condition is {{ param = \"<id>\", in = [...] }} or {{ param = ..., not_in = [...] }}")
            ctl = by_id.get(c["param"])
            if ctl is None:
                die(f"{where}: unknown param {c['param']!r}")
            if c["param"] == p["id"]:
                die(f"{where}: a param cannot depend on itself")
            if ctl["type"] == "popup":
                valid = list(range(1, len(ctl["items"]) + 1))
            elif ctl["type"] == "checkbox":
                valid = [0, 1]
            else:
                die(f"{where}: {c['param']!r} must be a popup or checkbox param (it is {ctl['type']!r})")
            if max(valid) > MAX_UI_VALUE:
                die(f"{where}: popup {c['param']!r} has more than {MAX_UI_VALUE} items")
            key = "in" if "in" in c else "not_in"
            vals = c[key]
            if not isinstance(vals, list) or not vals or not all(isinstance(v, int) and not isinstance(v, bool) for v in vals):
                die(f"{where}: {key} must be a non-empty list of integers")
            bad = [v for v in vals if v not in valid]
            if bad:
                die(f"{where}: {key} {bad} is outside the values {valid[0]}..{valid[-1]} of {c['param']!r}")
            mask = sum(1 << v for v in valid if (v in vals) == (key == "in"))
            if mask == 0:
                die(f"{where}: no value of {c['param']!r} would ever enable it")
            out.append((index[c["param"]], mask))
            controllers.add(c["param"])
        rules.append((index[p["id"]], out))
    return rules, controllers


def depth_ai(fx):
    """`depth_ai_item = N` on a popup param: item N (1-based) needs the depth AI model (Depth Anything V2 Small, Core ML).
    Returns (AE index of the popup, N), or None. The Effect Controls window then shows when the model is not there
    (the popup's label says so, aegl/src/params.cpp UpdateParamsUi), which takes PF_Cmd_UPDATE_PARAMS_UI."""
    found = None
    for i, p in enumerate(fx.get("params", [])):
        if "depth_ai_item" not in p:
            continue
        where = f"param {p['id']!r}: depth_ai_item"
        if p["type"] != "popup":
            die(f"{where} needs a popup param")
        n = p["depth_ai_item"]
        if not isinstance(n, int) or isinstance(n, bool) or not (1 <= n <= len(p["items"])):
            die(f"{where} must be an item number 1..{len(p['items'])}")
        if found:
            die(f"{where}: only one param per effect may name the depth AI item")
        found = (i + 1, n)
    return found


def wipe_edge(fx):
    """The wipe edge block, validated: its AE indices in WIPE_EDGE order (0 = absent), or None when the effect has none.

    A wipe opts in with `wipe_edge = true` and params with the reserved ids (WIPE_EDGE; the ids mean nothing special
    without the key): Direction and Auto Transition always, and the
    gradient / border / glow parts each whole or not at all. Auto Transition and a boiling glow make the output depend
    on time, so the manifest must say `time_varying = true` (the effect's hook asks aegl::WipeEdgeTimeVarying)."""
    if "wipe_edge" in fx and not isinstance(fx["wipe_edge"], bool):
        die("wipe_edge must be true or false")
    if not fx.get("wipe_edge", False):
        return None
    params = fx.get("params", [])
    index = {p["id"]: i + 1 for i, p in enumerate(params)}
    by_id = {p["id"]: p for p in params}
    for pid, typ in WIPE_EDGE:
        if pid in by_id and by_id[pid]["type"] != typ:
            die(f"wipe edge param {pid!r} must be a {typ} param (it is {by_id[pid]['type']!r})")
    for part, ids in WIPE_EDGE_PARTS.items():
        n = sum(i in index for i in ids)
        if part == "core" and n != len(ids):
            die(f"a wipe edge block needs both {ids} (has {[i for i in ids if i in index]})")
        if 0 < n < len(ids):
            die(f"wipe edge part {part!r} is all of {ids} or none (missing {[i for i in ids if i not in index]})")
    if len(by_id["transition_dir"]["items"]) != 2:
        die("wipe edge param 'transition_dir' must have exactly 2 items (this layer first, Transition To first)")
    if not fx.get("time_varying", False):
        die("a wipe edge block reads the time (Auto Transition, the glow's boil): set `time_varying = true`")
    if fx.get("archetype") not in ("two_input",):
        die("a wipe edge block is for archetype 'two_input' wipes")
    return [index.get(i, 0) for i in WIPE_EDGE_IDS]


def has_analysis(fx):
    return bool(fx.get("analysis", False))


def compute_flags(fx):
    gpu = fx.get("gpu", [])
    arch = fx.get("archetype")
    out1 = OUT1["DEEP_COLOR_AWARE"]
    out1_names = ["PF_OutFlag_DEEP_COLOR_AWARE"]
    if has_stops_param(fx):
        # A gradient_stops param draws and edits itself in the Effect Controls
        # window (PF_Cmd_EVENT): AE requires CUSTOM_UI at GLOBAL_SETUP / in the PiPL.
        out1 |= OUT1["CUSTOM_UI"]
        out1_names.append("PF_OutFlag_CUSTOM_UI")
    if ui_rules(fx)[0] or depth_ai(fx):
        # `enabled_when` rules and the depth AI status are delivered by PF_Cmd_UPDATE_PARAMS_UI, which AE sends only with
        # this flag (aegl's GlobalSetup refuses a rule table / AI status without it).
        out1 |= OUT1["SEND_UPDATE_PARAMS_UI"]
        out1_names.append("PF_OutFlag_SEND_UPDATE_PARAMS_UI")
    if arch in ("point", "generator", "two_input"):
        # Only truly per-pixel effects may claim independence from neighboring
        # pixels (AE_Effect.h:674-679 — AE may feed garbage in don't-care
        # regions otherwise). Neighborhood/blur archetypes must NOT set this.
        # two_input covers pointwise mixes (wipes/dissolves).
        # two_input_neighborhood (dissolve-through-X: an area-sampling core
        # runs inside the crossfade) deliberately gets NEITHER this flag NOR
        # I_EXPAND_BUFFER: the pad hook widens both checkouts for sampling,
        # but a transition's output never grows past the input union.
        out1 |= OUT1["PIX_INDEPENDENT"]
        out1_names.append("PF_OutFlag_PIX_INDEPENDENT")
    # "warp" (Tier-3 remaps) gets NEITHER flag: it samples arbitrary source
    # positions (not pixel-independent) but never grows the layer (the clip
    # hook pins the output to the input; aegl/warp_effect.h).
    if arch in ("neighborhood", "bounds_growing") or fx.get("expand_buffer", False):
        # Effects whose output extends past the input layer's bounds must hint
        # the render engine at GLOBAL_SETUP (AE_Effect.h:663-668; Resizer sample
        # does the same) or AE never requests pixels beyond the layer and the
        # spread gets cropped to a hard rectangle (first seen in-host on T0-01).
        out1 |= OUT1["I_EXPAND_BUFFER"]
        out1_names.append("PF_OutFlag_I_EXPAND_BUFFER")
    out2 = OUT2["SUPPORTS_SMART_RENDER"] | OUT2["FLOAT_COLOR_AWARE"] | OUT2["SUPPORTS_THREADED_RENDERING"]
    out2_names = ["PF_OutFlag2_SUPPORTS_SMART_RENDER", "PF_OutFlag2_FLOAT_COLOR_AWARE",
                  "PF_OutFlag2_SUPPORTS_THREADED_RENDERING"]
    if gpu:
        out2 |= OUT2["SUPPORTS_GPU_RENDER_F32"]
        out2_names.append("PF_OutFlag2_SUPPORTS_GPU_RENDER_F32")
    if "directx" in gpu:
        out2 |= OUT2["SUPPORTS_DIRECTX_RENDERING"]
        out2_names.append("PF_OutFlag2_SUPPORTS_DIRECTX_RENDERING")
    if fx.get("archetype") == "time":
        out2 |= OUT2["AUTOMATIC_WIDE_TIME_INPUT"]
        out2_names.append("PF_OutFlag2_AUTOMATIC_WIDE_TIME_INPUT")
    if fx.get("time_varying", False) or has_analysis(fx) or depth_ai(fx):
        # AE errors if GuidMixInPtr is called without this declaration
        # (in-host report 2026-07-15: "GuidMixInPtr callback should not be
        # called for without I_MIX_GUID_DEPENDENCIES"). Any effect whose hooks
        # set time_varying MUST set `time_varying = true` in its manifest —
        # aegl's GlobalSetup enforces the pairing at first load.
        # An effect with an Analyze button (`analysis = true`) mixes the analysis it renders from into the cache
        # key in every pre-render, so it needs the flag too.
        # An effect with an Estimated (AI) item (`depth_ai_item`) mixes whether the network really ran into the key.
        out2 |= OUT2["I_MIX_GUID_DEPENDENCIES"]
        out2_names.append("PF_OutFlag2_I_MIX_GUID_DEPENDENCIES")
    if has_analysis(fx):
        # The status line is rewritten from PF_Cmd_UPDATE_PARAMS_UI, which AE only sends to effects that
        # ask for it at GLOBAL_SETUP (AE_Effect.h:782). The analysis is a hidden arbitrary-data param, not
        # sequence_data: SEQUENCE_DATA_NEEDS_FLATTENING stays clear on purpose, and no CUSTOM_UI is needed.
        out1 |= OUT1["SEND_UPDATE_PARAMS_UI"]
        out1_names.append("PF_OutFlag_SEND_UPDATE_PARAMS_UI")
    return out1, out1_names, out2, out2_names


def validate(fx, suite, repo_root):
    display, match, slug = fx["display"], fx["match"], fx["slug"]
    prefix = suite["suite"]["prefix"]
    if len(display) > MAX_NAME_LEN:
        die(f"display name exceeds {MAX_NAME_LEN} chars: {display!r}")
    if not match.startswith(prefix + "_"):
        die(f"match name {match!r} must start with '{prefix}_'")
    if fx["category"] not in suite["suite"]["categories"]:
        die(f"category {fx['category']!r} not in approved list")
    if fx.get("archetype") not in ARCHETYPES:
        die(f"archetype {fx.get('archetype')!r} not one of {sorted(ARCHETYPES)}")
    params = fx.get("params", [])
    if len(params) > MAX_PARAMS:
        die(f"too many params ({len(params)} > {MAX_PARAMS})")
    seen = set()
    for p in params:
        if p["id"] in seen:
            die(f"duplicate param id {p['id']!r}")
        seen.add(p["id"])
        if p["type"] not in ("float", "popup", "checkbox", "angle", "point", "color", "layer", "gradient_stops",
                             "button", "analysis_data", "group", "group_end"):
            die(f"param {p['id']!r}: unsupported type {p['type']!r} (extend aegl first)")
        if p["type"] in ("group", "group_end"):
            # A twirl-down section (PF_Param_GROUP_START / _END) around the params between `group` and its
            # `group_end`. It starts collapsed: AE collapses every group unless the effect sets
            # PF_OutFlag2_PARAM_GROUP_START_COLLAPSED_FLAG, which none does (so no per-group key). No value, no rules.
            allowed = ("id", "type", "label") if p["type"] == "group" else ("id", "type")
            for k in p:
                if k not in allowed:
                    die(f"param {p['id']!r}: {p['type']} has no key {k!r}")
            if p["type"] == "group" and len(p.get("label", "")) == 0:
                die(f"param {p['id']!r}: a group needs a label")
        if p["type"] in ("button", "analysis_data") and len(p["label"]) > MAX_PARAM_NAME_LEN:
            die(f"param {p['id']!r}: label exceeds {MAX_PARAM_NAME_LEN} chars (AE's param name limit)")
        if p["type"] == "button":
            # AE's native momentary button (PF_Param_BUTTON). `label` = the row's name, `button` = the text on
            # the button, `status` = true makes it a disabled status line whose row name the effect rewrites.
            for k in p:
                if k not in ("id", "type", "label", "button", "status"):
                    die(f"param {p['id']!r}: button has no key {k!r}")
        if p["type"] == "analysis_data":
            # A hidden arbitrary-data param holding the effect's analysis result (aegl/analysis.h).
            for k in p:
                if k not in ("id", "type", "label"):
                    die(f"param {p['id']!r}: analysis_data has no key {k!r}")
        if p["type"] == "point":
            d = p.get("default", [50.0, 50.0])
            if len(d) != 2:
                die(f"param {p['id']!r}: point default must be [x_pct, y_pct]")
        if p["type"] == "color":
            d = p.get("default", [255, 255, 255])
            if len(d) != 3 or not all(0 <= c <= 255 for c in d):
                die(f"param {p['id']!r}: color default must be [r, g, b] in 0..255")
        if p["type"] == "gradient_stops":
            validate_stops_default(p)
    depth = 0
    for p in params:
        if p["type"] == "group":
            depth += 1
        elif p["type"] == "group_end":
            depth -= 1
            if depth < 0:
                die(f"param {p['id']!r}: group_end without an open group")
    if depth:
        die("a group is never closed (each `group` needs a `group_end` after its params)")
    ui_rules(fx)  # validates every enabled_when
    depth_ai(fx)
    wipe_edge(fx)
    if "expand_buffer" in fx and (not isinstance(fx["expand_buffer"], bool) or fx.get("archetype") != "time"):
        die("expand_buffer = true is for archetype 'time' effects whose output grows past the layer "
            "(the other growing archetypes set PF_OutFlag_I_EXPAND_BUFFER themselves)")
    if sum(1 for p in params if p["type"] == "gradient_stops") > MAX_STOP_PARAMS:
        die(f"at most {MAX_STOP_PARAMS} gradient_stops params per effect")
    # analysis = true <=> one analysis_data param + at least one action button + exactly one status line.
    n_data = sum(1 for p in params if p["type"] == "analysis_data")
    buttons = [p for p in params if p["type"] == "button"]
    if has_analysis(fx):
        if n_data != 1:
            die("analysis = true needs exactly one analysis_data param")
        if not any(not p.get("status", False) for p in buttons):
            die("analysis = true needs at least one action button param")
        if sum(1 for p in buttons if p.get("status", False)) != 1:
            die("analysis = true needs exactly one `status = true` button (the status line)")
    else:
        if n_data or buttons:
            die("analysis_data / button params need `analysis = true` (their hooks are the effect's Analysis())")
    # time_layers: layer params also checked out at the frame offsets.
    layer_ids = [p["id"] for p in params if p["type"] == "layer"]
    for lid in fx.get("time_layers", []):
        if fx.get("archetype") != "time":
            die("time_layers needs archetype 'time'")
        if lid not in layer_ids:
            die(f"time_layers: {lid!r} is not a layer param")
        if layer_ids.index(lid) > 2:
            die(f"time_layers: {lid!r} is past the third layer param")
    # Repo-wide match-name uniqueness.
    for other in sorted((repo_root / "effects").glob("*/effect.toml")):
        o = load_toml(other)
        if o["slug"] != slug and o["match"] == match:
            die(f"match name {match!r} already used by effects/{o['slug']}")
        if o["slug"] != slug and o["display"] == display:
            die(f"display name {display!r} already used by effects/{o['slug']}")


def validate_stops_default(p):
    """gradient_stops: default = [[pos, r, g, b, a], ...], 2..16 stops, every value 0..1."""
    d = p.get("default")
    if not isinstance(d, list) or not (2 <= len(d) <= MAX_GRADIENT_STOPS):
        die(f"param {p['id']!r}: gradient_stops default must list 2..{MAX_GRADIENT_STOPS} stops [pos, r, g, b, a]")
    for st in d:
        if not isinstance(st, list) or len(st) != 5 or not all(isinstance(v, (int, float)) and 0 <= v <= 1 for v in st):
            die(f"param {p['id']!r}: each gradient stop is [pos, r, g, b, a] with every value in 0..1")
    h = p.get("ui_height", DEFAULT_STOPS_UI_HEIGHT)
    if not isinstance(h, int) or not (48 <= h <= 400):
        die(f"param {p['id']!r}: ui_height must be an integer 48..400 (px)")


def stops_default_name(p):
    return "kStopsDefault" + ident(p["id"])


def emit_pipl(fx, suite, out1, out2, version, url):
    cat = f"{suite['suite']['category_prefix']} {fx['category']}"
    return f"""// GENERATED by tools/gen.py from effects/{fx['slug']}/effect.toml — do not edit.
#include "AEConfig.h"
#include "AE_EffectVers.h"

#ifndef AE_OS_WIN
\t#include "AE_General.r"
#endif

resource 'PiPL' (16000) {{
\t{{
\t\tKind {{ AEEffect }},
\t\tName {{ {cpp_str(fx['display'])} }},
\t\tCategory {{ {cpp_str(cat)} }},
#ifdef AE_OS_WIN
\t#if defined(AE_PROC_INTELx64)
\t\tCodeWin64X86 {{"EffectMain"}},
\t#elif defined(AE_PROC_ARM64)
\t\tCodeWinARM64 {{"EffectMain"}},
\t#endif
#elif defined(AE_OS_MAC)
\t\tCodeMacIntel64 {{"EffectMain"}},
\t\tCodeMacARM64 {{"EffectMain"}},
#endif
\t\tAE_PiPL_Version {{ 2, 0 }},
\t\tAE_Effect_Spec_Version {{ PF_PLUG_IN_VERSION, PF_PLUG_IN_SUBVERS }},
\t\tAE_Effect_Version {{ {version} }},
\t\tAE_Effect_Info_Flags {{ 0 }},
\t\tAE_Effect_Global_OutFlags {{ 0x{out1:X} }},
\t\tAE_Effect_Global_OutFlags_2 {{ 0x{out2:X} }},
\t\tAE_Effect_Match_Name {{ {cpp_str(fx['match'])} }},
\t\tAE_Reserved_Info {{ 0 }},
\t\tAE_Effect_Support_URL {{ {cpp_str(url)} }}
\t}}
}};
"""


def param_spec_initializer(p, supervise=False):
    # Field order mirrors aegl::ParamSpec: type, label, dflt, valid_min, valid_max,
    # slider_min, slider_max, precision, popup_items, popup_count, dflt2, dflt3,
    # then (defaulted) stops_default, stops_count, ui_height, supervise.
    t = p["type"]
    label = cpp_str(p.get("label", ""))
    tail = ", nullptr, 0, 0, true" if supervise else ""
    if t == "float":
        return (f"{{ aegl::ParamType::FloatSlider, {label}, {p['default']}, "
                f"{p['min']}, {p['max']}, {p['slider_min']}, {p['slider_max']}, "
                f"{p.get('precision', 1)}, nullptr, 0, 0, 0 }}")
    if t == "popup":
        items = p["items"]
        joined = cpp_str("|".join(items))
        return (f"{{ aegl::ParamType::Popup, {label}, {p['default']}, 0, 0, 0, 0, 0, "
                f"{joined}, {len(items)}, 0, 0{tail} }}")
    if t == "checkbox":
        dflt = 1 if p.get("default", False) else 0
        return (f"{{ aegl::ParamType::Checkbox, {label}, {dflt}, 0, 0, 0, 0, 0, "
                f"nullptr, 0, 0, 0{tail} }}")
    if t == "angle":
        return (f"{{ aegl::ParamType::Angle, {label}, {p.get('default', 0.0)}, "
                f"0, 0, 0, 0, 0, nullptr, 0, 0, 0 }}")
    if t == "point":
        d = p.get("default", [50.0, 50.0])
        return (f"{{ aegl::ParamType::Point, {label}, {d[0]}, 0, 0, 0, 0, 0, "
                f"nullptr, 0, {d[1]}, 0 }}")
    if t == "color":
        d = p.get("default", [255, 255, 255])
        return (f"{{ aegl::ParamType::Color, {label}, {d[0]}, 0, 0, 0, 0, 0, "
                f"nullptr, 0, {d[1]}, {d[2]} }}")
    if t == "layer":
        return (f"{{ aegl::ParamType::Layer, {label}, 0, 0, 0, 0, 0, 0, "
                f"nullptr, 0, 0, 0 }}")
    if t == "gradient_stops":
        return (f"{{ aegl::ParamType::GradientStops, {label}, 0, 0, 0, 0, 0, 0, "
                f"nullptr, 0, 0, 0, {stops_default_name(p)}, {len(p['default'])}, "
                f"{p.get('ui_height', DEFAULT_STOPS_UI_HEIGHT)} }}")
    if t == "button":
        # dflt: 0 action button (supervised), 1 status line (disabled). The button text rides in popup_items;
        # popup_count stays 0.
        status = 1 if p.get("status", False) else 0
        face = cpp_str(p.get("button", p["label"]))
        return (f"{{ aegl::ParamType::Button, {label}, {status}, 0, 0, 0, 0, 0, "
                f"{face}, 0, 0, 0 }}")
    if t == "group":
        return (f"{{ aegl::ParamType::GroupStart, {label}, 1, 0, 0, 0, 0, 0, "
                f"nullptr, 0, 0, 0 }}")
    if t == "group_end":
        return (f"{{ aegl::ParamType::GroupEnd, \"\", 0, 0, 0, 0, 0, 0, "
                f"nullptr, 0, 0, 0 }}")
    if t == "analysis_data":
        return (f"{{ aegl::ParamType::AnalysisData, {label}, 0, 0, 0, 0, 0, 0, "
                f"nullptr, 0, 0, 0 }}")
    die(f"unhandled param type {t}")


def emit_header(fx, suite, out1, out1_names, out2, out2_names, version, url):
    ns = "fx_" + fx["slug"]
    cat = f"{suite['suite']['category_prefix']} {fx['category']}"
    v = fx["version"]
    params = fx.get("params", [])
    enum_lines = ["\tkParam_Input = 0,"]
    for p in params:
        enum_lines.append(f"\tkParam_{ident(p['id'])},")
    enum_lines.append("\tkNumParams")
    rules, controllers = ui_rules(fx)
    controllers = set(controllers) | {p["id"] for p in params if "depth_ai_item" in p}
    spec_lines = ",\n\t".join(param_spec_initializer(p, p["id"] in controllers) for p in params) or ""
    if rules:
        def cond(c):
            return f"{{ {c[0]}, 0x{c[1]:X}u }}"
        rule_lines = ",\n\t".join(
            f"{{ {t}, {len(cs)}, {{ {', '.join(cond(c) for c in cs)} }} }}" for t, cs in rules)
        rules_table = (f"// `enabled_when` rules (aegl/ui_rules.h): target AE index, condition count, "
                       f"{{ controlling AE index, enabling-value bit set }}.\n"
                       f"inline constexpr aegl::UiRule kUiRules[] = {{\n\t{rule_lines}\n}};\n"
                       f"inline constexpr int kNumUiRules = {len(rules)};\n\n")
    else:
        rules_table = ""
    # gradient_stops defaults: flat {pos, r, g, b, a} lists the ParamSpec points at.
    stops_tables = "".join(
        f"inline constexpr float {stops_default_name(p)}[] = {{\n\t"
        + ",\n\t".join(", ".join(repr(float(v)) + "f" for v in st) for st in p["default"])
        + "\n};\n\n"
        for p in params if p["type"] == "gradient_stops")
    edge = wipe_edge(fx)
    edge_table = (f"// The wipe edge block (aegl/wipe_effect.h WipeEdgeSlot order): AE param indices, 0 = absent.\n"
                  f"inline constexpr int kWipeEdgeIdx[{len(edge)}] = {{ {', '.join(str(i) for i in edge)} }};\n\n"
                  ) if edge else ""
    about = f"{fx['display']} — part of {suite['suite']['name']}. {suite['suite']['copyright']}."
    return f"""// GENERATED by tools/gen.py from effects/{fx['slug']}/effect.toml — do not edit.
#pragma once
#include "aegl/aegl.h"

namespace {ns}_gen {{

inline constexpr char kDisplayName[] = {cpp_str(fx['display'])};
inline constexpr char kMatchName[]   = {cpp_str(fx['match'])};
inline constexpr char kCategory[]    = {cpp_str(cat)};
inline constexpr char kSupportURL[]  = {cpp_str(url)};
inline constexpr char kAbout[]       = {cpp_str(about)};

// Version literal is mirrored into the PiPL; PF_VERSION re-verifies the packing.
inline constexpr A_u_long kVersion = 0x{version:X}uL;
static_assert(kVersion == (A_u_long)PF_VERSION({v['major']}, {v['minor']}, {v['bug']},
    PF_Stage_{stage_enum(fx)}, {v['build']}),
    "gen.py version packing drifted from PF_VERSION");

// Flag constants; the hex literals are the exact values written into the PiPL.
inline constexpr A_long kOutFlags  = {' | '.join(out1_names)};
inline constexpr A_long kOutFlags2 = {' | '.join(out2_names)};
static_assert(kOutFlags  == 0x{out1:X}L,  "gen.py OutFlags table drifted from AE_Effect.h — fix OUT1");
static_assert(kOutFlags2 == 0x{out2:X}L, "gen.py OutFlags2 table drifted from AE_Effect.h — fix OUT2");

enum ParamIdx {{
{chr(10).join(enum_lines)}
}};

{stops_tables}{rules_table}{edge_table}inline constexpr aegl::ParamSpec kParams[] = {{
\t{spec_lines}
}};
static_assert(kNumParams - 1 == (int)(sizeof(kParams) / sizeof(kParams[0])), "param table size mismatch");

}} // namespace {ns}_gen
"""


def stage_enum(fx):
    # Emits the PF_Stage_* enumerator name for the static_assert.
    return {"develop": "DEVELOP", "alpha": "ALPHA", "beta": "BETA", "release": "RELEASE"}[fx["version"]["stage"]]


def emit_registration(fx):
    ns = "fx_" + fx["slug"]
    # TimeOp effects supply `const aegl::TimeHooks& Time();` (frames hook).
    time_hooks = f"&{ns}::Time()" if fx.get("archetype") == "time" else "nullptr"
    layer_ids = [p["id"] for p in fx.get("params", []) if p["type"] == "layer"]
    time_layers = sum(1 << layer_ids.index(lid) for lid in fx.get("time_layers", []))
    # Effects with a gradient_stops param carry the arbitrary-data + custom-UI
    # handlers (aegl/src/arb_stops.cpp, stops_ui.cpp); every other plug-in
    # passes null and never links them.
    stops_hooks = "&aegl::kStopsHooks" if has_stops_param(fx) else "nullptr"
    has_rules = bool(ui_rules(fx)[0])
    rules_init = f"{ns}_gen::kUiRules,\n\t\t{ns}_gen::kNumUiRules," if has_rules else "nullptr,\n\t\t0,"
    # Effects with a depth AI item: the popup, the item, and the state probe (only these plug-ins reference the Core ML code).
    ai = depth_ai(fx)
    if ai:
        ai_include = '#include "aegl/depth_coreml.h"\n'
        ai_init = f"\n\t\t{ai[0]},\n\t\t{ai[1]},\n\t\t&aegl::DepthAiStateInt,\n\t\t&aegl::DepthAiEnsureInt,"
    else:
        ai_include = ""
        ai_init = ""
    # A wipe edge block's Auto Transition reads the layer's trimmed span while it is on (EffectDesc::span_param = its AE
    # index; the last member: the AI members before it are spelled out when the effect has no AI item). Every other
    # effect's registration is unchanged.
    edge = wipe_edge(fx)
    if edge:
        if not ai:
            ai_init = "\n\t\t0,\n\t\t0,\n\t\tnullptr,\n\t\tnullptr,"
        ai_init += f"\n\t\t{edge[1]},  // span_param: Auto Transition"
    # Effects with an Analyze button supply `const aegl::AnalysisHooks& Analysis();` (their analysis.cpp).
    analysis_hooks = f"&{ns}::Analysis()" if has_analysis(fx) else "nullptr"
    return f"""// GENERATED by tools/gen.py from effects/{fx['slug']}/effect.toml — do not edit.
#include "effect_gen.h"
#include "render.h"
{ai_include}
static const aegl::EffectDesc& Desc()
{{
\tstatic const aegl::EffectDesc d = {{
\t\t{ns}_gen::kDisplayName,
\t\t{ns}_gen::kMatchName,
\t\t{ns}_gen::kCategory,
\t\t{ns}_gen::kSupportURL,
\t\t{ns}_gen::kAbout,
\t\t{ns}_gen::kVersion,
\t\t{ns}_gen::kOutFlags,
\t\t{ns}_gen::kOutFlags2,
\t\t{ns}_gen::kParams,
\t\t{ns}_gen::kNumParams,
\t\t{ns}::Hooks(),
\t\t{time_hooks},
\t\t{time_layers},
\t\t{stops_hooks},
\t\t{analysis_hooks},
\t\t{rules_init}{ai_init}
\t}};
\treturn d;
}}

extern "C" DllExport PF_Err EffectMain(
\tPF_Cmd cmd, PF_InData* in_data, PF_OutData* out_data,
\tPF_ParamDef* params[], PF_LayerDef* output, void* extra)
{{
\treturn aegl::DispatchMain(Desc(), cmd, in_data, out_data, params, output, extra);
}}

extern "C" DllExport PF_Err PluginDataEntryFunction2(
\tPF_PluginDataPtr inPtr, PF_PluginDataCB2 inPluginDataCallBackPtr,
\tSPBasicSuite* inSPBasicSuitePtr, const char* inHostName, const char* inHostVersion)
{{
\t(void)inSPBasicSuitePtr; (void)inHostName; (void)inHostVersion;
\tPF_Err result = PF_Err_INVALID_CALLBACK;
\tresult = PF_REGISTER_EFFECT_EXT2(
\t\tinPtr, inPluginDataCallBackPtr,
\t\t{ns}_gen::kDisplayName,
\t\t{ns}_gen::kMatchName,
\t\t{ns}_gen::kCategory,
\t\tAE_RESERVED_INFO,
\t\t"EffectMain",
\t\t{ns}_gen::kSupportURL);
\treturn result;
}}
"""


TEST_KEYS = {
    # [test] table (optional) -> tests/host fxtest tolerances. Defaults are the
    # strict ones; loosen only with a written reason in the manifest ("notes").
    "gpu_eps": 1e-5,             # max |OpenCL - CPU 32f| per channel
    "gpu_outlier_frac": 0.0,     # fraction of values allowed over gpu_eps
                                 # (hard-threshold effects: a 1-ulp field
                                 # difference can flip a pixel)
    "gpu_rel": 0.0,              # + this x |CPU value| on top of gpu_eps
                                 # (unbounded HDR outputs, e.g. log -> linear:
                                 # float ulps grow with the value)
    "depth_lsb8": 1.0,           # 8bpc vs 32f, in 8-bit LSBs
    "depth_lsb16": 8.0,          # 16bpc vs 32f, in 16-bit LSBs (of 32768)
    "depth_outlier_frac": 0.0,   # fraction allowed over the depth tolerance
    "roi_eps": 0.0,              # sub-rect render vs full-frame crop
    "random_sets": 12,           # random parameter sets after the defaults
    # The same tolerances for the parameter sets that choose the depth AI item (manifest `depth_ai_item`): a network turns a
    # handful of input bytes that round differently (8 / 16 bpc vs 32f, CPU vs GPU cells) into ~1e-3 of difference in its
    # output. Default: the plain ones.
    "ai_gpu_eps": None,
    "ai_gpu_outlier_frac": None,
    "ai_depth_lsb8": None,
    "ai_depth_lsb16": None,
    "ai_depth_outlier_frac": None,
}


def emit_test_config(fx):
    t = dict(fx.get("test", {}))
    notes = t.pop("notes", "")
    progress = t.pop("progress", None)
    for k in t:
        if k not in TEST_KEYS:
            die(f"[test] key {k!r} unknown (known: {sorted(TEST_KEYS)} + progress, notes)")
    vals = {k: t.get(k, v) for k, v in TEST_KEYS.items()}
    for k in ("gpu_eps", "gpu_outlier_frac", "depth_lsb8", "depth_lsb16", "depth_outlier_frac"):
        if vals["ai_" + k] is None:
            vals["ai_" + k] = vals[k]
    progress_idx = 0
    if progress is not None:
        ids = [p["id"] for p in fx.get("params", [])]
        if progress not in ids:
            die(f"[test] progress={progress!r} is not a param id")
        progress_idx = ids.index(progress) + 1
    gpu = bool(fx.get("gpu", []))
    rules = ui_rules(fx)[0]
    ai = depth_ai(fx) or (0, 0)
    edge = wipe_edge(fx)
    rule_lines = ",\n    ".join(
        f"{{ {t}, {len(cs)}, {{ " + ", ".join(f"{{ {c[0]}, 0x{c[1]:X}u }}" for c in cs) + " } }" for t, cs in rules) \
        if rules else "{ 0, 0, {} }"
    return f"""// GENERATED by tools/gen.py from effects/{fx['slug']}/effect.toml — do not edit.
// Linux verification rig (tests/host/fxtest_main.cpp) configuration.
// {notes}
#pragma once
#include "aegl/ui_rules.h"

namespace fxtest_cfg {{

// The manifest's `enabled_when` rules (the same table the plug-in carries; the rig checks what the plug-in does with it).
inline constexpr int kNumUiRules = {len(rules)};
inline constexpr aegl::UiRule kUiRules[] = {{
    {rule_lines}
}};

inline constexpr char kSlug[] = {cpp_str(fx['slug'])};
inline constexpr bool kHasGpu = {'true' if gpu else 'false'};
inline constexpr double kGpuEps = {float(vals['gpu_eps'])!r};
inline constexpr double kGpuOutlierFrac = {float(vals['gpu_outlier_frac'])!r};
inline constexpr double kGpuRel = {float(vals['gpu_rel'])!r};
inline constexpr double kDepthLsb8 = {float(vals['depth_lsb8'])!r};
inline constexpr double kDepthLsb16 = {float(vals['depth_lsb16'])!r};
inline constexpr double kDepthOutlierFrac = {float(vals['depth_outlier_frac'])!r};
inline constexpr double kRoiEps = {float(vals['roi_eps'])!r};
inline constexpr int kRandomSets = {int(vals['random_sets'])};
// The tolerances for a parameter set that chooses the depth AI item (the plain ones unless the manifest says otherwise).
inline constexpr double kAiGpuEps = {float(vals['ai_gpu_eps'])!r};
inline constexpr double kAiGpuOutlierFrac = {float(vals['ai_gpu_outlier_frac'])!r};
inline constexpr double kAiDepthLsb8 = {float(vals['ai_depth_lsb8'])!r};
inline constexpr double kAiDepthLsb16 = {float(vals['ai_depth_lsb16'])!r};
inline constexpr double kAiDepthOutlierFrac = {float(vals['ai_depth_outlier_frac'])!r};
inline constexpr int kProgressParam = {progress_idx};  // AE param index, 0 = none
// The wipe edge block's Direction popup (item 2 = Transition To first) and Auto Transition checkbox: AE indices, 0 = none.
inline constexpr int kDirParam = {edge[0] if edge else 0};
inline constexpr int kAutoParam = {edge[1] if edge else 0};
// The popup with a depth AI item (manifest `depth_ai_item`): its AE index and the 1-based item, 0 = the effect has none.
inline constexpr int kAiParam = {ai[0]};
inline constexpr int kAiItem = {ai[1]};

}}  // namespace fxtest_cfg
"""


def emit_cmake(fx):
    gpu = fx.get("gpu", [])
    return f"""# GENERATED by tools/gen.py from effects/{fx['slug']}/effect.toml — do not edit.
set(MRD_FX_SLUG "{fx['slug']}")
set(MRD_FX_BINARY "{fx['match']}")
set(MRD_FX_GPU_METAL {'ON' if 'metal' in gpu else 'OFF'})
set(MRD_FX_GPU_CUDA {'ON' if 'cuda' in gpu else 'OFF'})
set(MRD_FX_GPU_DIRECTX {'ON' if 'directx' in gpu else 'OFF'})
set(MRD_FX_DEPTH_AI {'ON' if depth_ai(fx) else 'OFF'})
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--suite", required=True, type=pathlib.Path)
    ap.add_argument("--effect", required=True, type=pathlib.Path, help="path to effect.toml")
    ap.add_argument("--out", required=True, type=pathlib.Path, help="output directory")
    args = ap.parse_args()

    suite = load_toml(args.suite)
    fx = load_toml(args.effect)
    repo_root = args.suite.resolve().parent
    validate(fx, suite, repo_root)

    out1, out1_names, out2, out2_names = compute_flags(fx)
    v = fx["version"]
    version = pack_version(v["major"], v["minor"], v["bug"], v["stage"], v["build"])
    url = suite["suite"]["support_url_base"] + fx["slug"]

    args.out.mkdir(parents=True, exist_ok=True)
    writes = {
        "pipl.r": emit_pipl(fx, suite, out1, out2, version, url),
        "effect_gen.h": emit_header(fx, suite, out1, out1_names, out2, out2_names, version, url),
        "registration.cpp": emit_registration(fx),
        "effect.cmake": emit_cmake(fx),
        "test_config.h": emit_test_config(fx),
    }
    for name, content in writes.items():
        p = args.out / name
        if not p.exists() or p.read_text() != content:  # don't touch mtimes needlessly
            p.write_text(content)
    print(f"gen.py: {fx['slug']} ok -> {args.out}")


if __name__ == "__main__":
    main()
