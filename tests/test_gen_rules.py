#!/usr/bin/env python3
"""tools/gen.py: the manifest's `enabled_when` rules (aegl/ui_rules.h) — parsing, validation, and what is emitted.

No After Effects, no compiler: loads gen.py as a module and checks the rule table, the flag, the SUPERVISE marking and
every way a manifest can get it wrong (each must stop the generator with a message, never emit a wrong table).
Run by ctest as `gen_ui_rules`.
"""
import contextlib
import importlib.util
import io
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parent.parent
spec = importlib.util.spec_from_file_location("meridian_gen", ROOT / "tools" / "gen.py")
gen = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen)
SUITE = gen.load_toml(ROOT / "suite.toml")


def fx_with(*params):
    return {"slug": "t", "display": "MRD T", "match": "MRD_T", "category": "Utility", "archetype": "point",
            "version": {"major": 1, "minor": 0, "bug": 0, "stage": "develop", "build": 1},
            "params": list(params)}


def popup(pid, n, **extra):
    return dict({"id": pid, "type": "popup", "label": pid, "items": [f"i{k}" for k in range(1, n + 1)], "default": 1}, **extra)


def check(pid, **extra):
    return dict({"id": pid, "type": "checkbox", "label": pid, "default": False}, **extra)


def slider(pid, **extra):
    return dict({"id": pid, "type": "float", "label": pid, "default": 0.0, "min": 0.0, "max": 1.0,
                 "slider_min": 0.0, "slider_max": 1.0}, **extra)


class Rules(unittest.TestCase):
    def fails(self, fx, needle):
        err = io.StringIO()
        with contextlib.redirect_stderr(err), self.assertRaises(SystemExit):
            gen.ui_rules(fx)
        self.assertIn(needle, err.getvalue())

    def test_in_and_not_in_masks(self):
        r, ctl = gen.ui_rules(fx_with(popup("src", 3), slider("t", enabled_when={"param": "src", "in": [1, 2]})))
        self.assertEqual(r, [(2, [(1, 0b110)])])
        self.assertEqual(ctl, {"src"})
        r, _ = gen.ui_rules(fx_with(popup("src", 3), slider("t", enabled_when={"param": "src", "not_in": [3]})))
        self.assertEqual(r, [(2, [(1, 0b110)])])
        r, _ = gen.ui_rules(fx_with(popup("src", 3), slider("t", enabled_when={"param": "src", "not_in": [1]})))
        self.assertEqual(r, [(2, [(1, 0b1100)])])

    def test_checkbox_controller(self):
        r, _ = gen.ui_rules(fx_with(check("on"), slider("t", enabled_when={"param": "on", "in": [1]})))
        self.assertEqual(r, [(2, [(1, 0b10)])])
        r, _ = gen.ui_rules(fx_with(check("on"), slider("t", enabled_when={"param": "on", "in": [0]})))
        self.assertEqual(r, [(2, [(1, 0b01)])])

    def test_all_conditions_must_hold_and_target_may_come_first(self):
        fx = fx_with(slider("t", enabled_when=[{"param": "a", "in": [2]}, {"param": "b", "in": [1]}]), popup("a", 2), check("b"))
        r, ctl = gen.ui_rules(fx)
        self.assertEqual(r, [(1, [(2, 0b100), (3, 0b10)])])
        self.assertEqual(ctl, {"a", "b"})

    def test_no_rules_no_flag_no_supervise(self):
        fx = fx_with(popup("a", 2), slider("t"))
        self.assertEqual(gen.ui_rules(fx), ([], set()))
        out1, names, _, _ = gen.compute_flags(fx)
        self.assertFalse(out1 & gen.OUT1["SEND_UPDATE_PARAMS_UI"])
        self.assertNotIn("PF_OutFlag_SEND_UPDATE_PARAMS_UI", names)

    def test_rules_set_the_flag_and_mark_only_controllers(self):
        fx = fx_with(popup("src", 3), popup("other", 2), slider("t", enabled_when={"param": "src", "in": [1]}))
        out1, names, _, _ = gen.compute_flags(fx)
        self.assertTrue(out1 & gen.OUT1["SEND_UPDATE_PARAMS_UI"])
        self.assertIn("PF_OutFlag_SEND_UPDATE_PARAMS_UI", names)
        rules, ctl = gen.ui_rules(fx)
        init = [gen.param_spec_initializer(p, p["id"] in ctl) for p in fx["params"]]
        self.assertTrue(init[0].endswith("nullptr, 0, 0, true }"), init[0])   # src: supervised
        self.assertFalse("true" in init[1])                                     # other: not
        self.assertFalse("true" in init[2])                                     # t: not

    def test_emitted_header_and_registration(self):
        fx = fx_with(popup("src", 3), slider("t", enabled_when={"param": "src", "in": [1, 3]}))
        suite = {"suite": {"name": "Meridian", "prefix": "MRD", "category_prefix": "Meridian",
                           "support_url_base": "https://x/", "copyright": "c", "categories": ["Utility"], "vendor": "v"}}
        out1, n1, out2, n2 = gen.compute_flags(fx)
        hdr = gen.emit_header(fx, suite, out1, n1, out2, n2, 1, "u")
        self.assertIn("inline constexpr aegl::UiRule kUiRules[] = {\n\t{ 2, 1, { { 1, 0xAu } } }\n};", hdr)
        self.assertIn("inline constexpr int kNumUiRules = 1;", hdr)
        reg = gen.emit_registration(fx)
        self.assertIn("fx_t_gen::kUiRules,\n\t\tfx_t_gen::kNumUiRules,", reg)
        plain = fx_with(popup("src", 3), slider("t"))
        self.assertNotIn("kUiRules", gen.emit_header(plain, suite, out1, n1, out2, n2, 1, "u"))
        self.assertIn("nullptr,\n\t\t0,", gen.emit_registration(plain))
        cfg = gen.emit_test_config(fx)
        self.assertIn("kNumUiRules = 1;", cfg)
        self.assertIn("{ 2, 1, { { 1, 0xAu } } }", cfg)
        self.assertIn("kNumUiRules = 0;", gen.emit_test_config(plain))

    def test_rejects_bad_manifests(self):
        a = popup("a", 3)
        for bad, needle in (
            ({"param": "nope", "in": [1]}, "unknown param"),
            ({"param": "t", "in": [1]}, "cannot depend on itself"),
            ({"param": "f", "in": [1]}, "must be a popup or checkbox"),
            ({"param": "a", "in": [4]}, "is outside the values 1..3"),
            ({"param": "a", "in": [0]}, "is outside the values 1..3"),
            ({"param": "a", "in": [1], "not_in": [2]}, "each condition is"),
            ({"param": "a"}, "each condition is"),
            ({"param": "a", "in": []}, "non-empty list of integers"),
            ({"param": "a", "in": [True]}, "non-empty list of integers"),
            ({"param": "a", "in": ["1"]}, "non-empty list of integers"),
            ({"param": "a", "not_in": [1, 2, 3]}, "would ever enable it"),
            ({"param": "a", "in": [1], "extra": 1}, "each condition is"),
            ({"in": [1]}, "each condition is"),
        ):
            with self.subTest(bad=bad):
                self.fails(fx_with(a, slider("f"), slider("t", enabled_when=bad)), needle)
        self.fails(fx_with(check("c"), slider("t", enabled_when={"param": "c", "in": [2]})), "is outside the values 0..1")
        self.fails(fx_with(a, slider("t", enabled_when=[])), "must be a table or a list")
        self.fails(fx_with(a, slider("t", enabled_when=[{"param": "a", "in": [1]}] * (gen.MAX_UI_CONDS + 1))),
                   "must be a table or a list")
        self.fails(fx_with(a, slider("t", enabled_when="a")), "must be a table or a list")
        self.fails(fx_with(popup("big", 40), slider("t", enabled_when={"param": "big", "in": [1]})), "more than 31 items")
        self.fails(fx_with(a, {"id": "g", "type": "gradient_stops", "label": "g", "default": [[0, 0, 0, 0, 1], [1, 1, 1, 1, 1]],
                               "enabled_when": {"param": "a", "in": [1]}}), "not supported on a gradient_stops")

    def test_shipped_z_defocus(self):
        fx = gen.load_toml(ROOT / "effects" / "z_defocus" / "effect.toml")
        ids = [p["id"] for p in fx["params"]]
        rules, ctl = gen.ui_rules(fx)
        src = ids.index("depth_source") + 1
        self.assertEqual(ctl, {"depth_source"})
        self.assertEqual(rules, [(ids.index("depth") + 1, [(src, 0b110)]),
                                 (ids.index("extend_depth_edges") + 1, [(src, 0b110)])])
        gen.validate(fx, gen.load_toml(ROOT / "suite.toml"), ROOT)   # the whole manifest still validates


class DepthAi(unittest.TestCase):
    """`depth_ai_item = N` on a popup (the Estimated (AI) item: the Effect Controls name the popup when the model is missing) and
    `expand_buffer` (a `time` effect whose output grows past the layer)."""

    def fails(self, fx, needle):
        err = io.StringIO()
        with contextlib.redirect_stderr(err), self.assertRaises(SystemExit):
            gen.validate(fx, gen.load_toml(ROOT / "suite.toml"), ROOT)
        self.assertIn(needle, err.getvalue())

    def test_the_item_and_the_popup_index(self):
        self.assertIsNone(gen.depth_ai(fx_with(popup("a", 3))))
        self.assertEqual(gen.depth_ai(fx_with(slider("s"), popup("a", 4, depth_ai_item=4))), (2, 4))
        self.assertEqual(gen.depth_ai(fx_with(popup("a", 2, depth_ai_item=1))), (1, 1))

    def test_flag_supervise_and_the_emitted_tables(self):
        plain = fx_with(popup("a", 3), slider("t"))
        fx = fx_with(popup("a", 3, depth_ai_item=3), slider("t"))
        suite = {"suite": {"name": "Meridian", "prefix": "MRD", "category_prefix": "Meridian",
                           "support_url_base": "https://x/", "copyright": "c", "categories": ["Utility"], "vendor": "v"}}
        out1, names, out2, n2 = gen.compute_flags(fx)
        self.assertTrue(out1 & gen.OUT1["SEND_UPDATE_PARAMS_UI"])
        self.assertIn("PF_OutFlag_SEND_UPDATE_PARAMS_UI", names)
        self.assertFalse(gen.compute_flags(plain)[0] & gen.OUT1["SEND_UPDATE_PARAMS_UI"])
        hdr = gen.emit_header(fx, suite, out1, names, out2, n2, 1, "u")
        self.assertIn("nullptr, 0, 0, true }", hdr.split("kParams[]")[1] if "kParams[]" in hdr else hdr)  # the popup is supervised
        reg = gen.emit_registration(fx)
        self.assertIn('#include "aegl/depth_coreml.h"', reg)
        self.assertIn("1,\n\t\t3,\n\t\t&aegl::DepthAiStateInt,", reg)
        reg0 = gen.emit_registration(plain)
        self.assertNotIn("depth_coreml", reg0)
        self.assertNotIn("DepthAiStateInt", reg0)
        self.assertIn("kAiParam = 1;", gen.emit_test_config(fx))
        self.assertIn("kAiItem = 3;", gen.emit_test_config(fx))
        self.assertIn("kAiParam = 0;", gen.emit_test_config(plain))
        self.assertIn("set(MRD_FX_DEPTH_AI ON)", gen.emit_cmake(fx))
        self.assertIn("set(MRD_FX_DEPTH_AI OFF)", gen.emit_cmake(plain))

    def test_ai_tolerances_default_to_the_plain_ones(self):
        fx = fx_with(popup("a", 3, depth_ai_item=3))
        fx["test"] = {"gpu_eps": 3e-4, "depth_lsb8": 5.0, "ai_gpu_eps": 1e-3}
        cfg = gen.emit_test_config(fx)
        self.assertIn("kAiGpuEps = 0.001;", cfg)       # its own
        self.assertIn("kAiDepthLsb8 = 5.0;", cfg)      # the plain one
        self.assertIn("kGpuEps = 0.0003;", cfg)

    def test_rejects_bad_manifests(self):
        self.fails(fx_with(slider("s", depth_ai_item=1)), "needs a popup param")
        self.fails(fx_with(popup("a", 3, depth_ai_item=0)), "must be an item number 1..3")
        self.fails(fx_with(popup("a", 3, depth_ai_item=4)), "must be an item number 1..3")
        self.fails(fx_with(popup("a", 3, depth_ai_item=True)), "must be an item number 1..3")
        self.fails(fx_with(popup("a", 3, depth_ai_item=2), popup("b", 3, depth_ai_item=3)), "only one param per effect")
        bad = fx_with(popup("a", 3))
        bad["expand_buffer"] = True            # the point archetype of fx_with: not a `time` effect
        self.fails(bad, "expand_buffer = true is for archetype 'time'")

    def test_expand_buffer_sets_the_flag_on_a_time_effect(self):
        fx = fx_with(popup("a", 3))
        fx["archetype"] = "time"
        self.assertFalse(gen.compute_flags(fx)[0] & gen.OUT1["I_EXPAND_BUFFER"])
        fx["expand_buffer"] = True
        self.assertTrue(gen.compute_flags(fx)[0] & gen.OUT1["I_EXPAND_BUFFER"])


class ShippedDepthAi(unittest.TestCase):
    """Every effect that offers Estimated (AI): a popup this work appended after every existing parameter (nothing moved, so saved projects
    open as before; MRD Z Defocus's Depth Source already existed and only gained its fourth item), its default is the behavior the effect
    had before the option existed, and the AI item is the last item."""

    # slug -> (popup id, default item (the old behavior), AI item, number of items, appended last by this work)
    EXPECT = {
        "depth_estimate": ("method", 1, 2, 2, True),
        "z_defocus": ("depth_source", 2, 4, 4, False),   # Extend Depth Edges (2026-10-06) comes after it
        "z_blur": ("depth_source", 2, 4, 4, True),
        "z_convolve": ("depth_source", 2, 4, 4, True),
        "z_fog": ("depth_source", 2, 4, 4, True),
        "z_fog_exp": ("depth_source", 2, 4, 4, True),
        "z_glow": ("depth_source", 2, 4, 4, True),
        "z_comp": ("depth_source", 1, 3, 3, True),
    }

    def test_manifests(self):
        suite = gen.load_toml(ROOT / "suite.toml")
        for slug, (pid, default, ai_item, n_items, last) in self.EXPECT.items():
            with self.subTest(slug=slug):
                fx = gen.load_toml(ROOT / "effects" / slug / "effect.toml")
                gen.validate(fx, suite, ROOT)
                ids = [p["id"] for p in fx["params"]]
                if last:
                    self.assertEqual(ids[-1], pid, "the new popup must be appended after every existing parameter")
                p = fx["params"][ids.index(pid)]
                self.assertEqual((p["default"], p["depth_ai_item"], len(p["items"])), (default, ai_item, n_items))
                self.assertEqual(gen.depth_ai(fx), (ids.index(pid) + 1, ai_item))
                self.assertEqual(fx["archetype"], "time")
                out1, names, _, n2 = gen.compute_flags(fx)
                self.assertTrue(out1 & gen.OUT1["SEND_UPDATE_PARAMS_UI"])
                self.assertIn("PF_OutFlag2_AUTOMATIC_WIDE_TIME_INPUT", n2)

    def test_only_these_effects_have_an_ai_item(self):
        have = set()
        for f in sorted((ROOT / "effects").glob("*/effect.toml")):
            if gen.depth_ai(gen.load_toml(f)):
                have.add(f.parent.name)
        self.assertEqual(have, set(self.EXPECT))

    def test_z_glow_keeps_its_growing_output_flag(self):
        fx = gen.load_toml(ROOT / "effects" / "z_glow" / "effect.toml")
        self.assertTrue(fx.get("expand_buffer"))
        self.assertTrue(gen.compute_flags(fx)[0] & gen.OUT1["I_EXPAND_BUFFER"])



# ---------------------------------------------------------------- wipe edge block + groups

def wipe_fx(*extra_params, **top):
    """A minimal two_input wipe with the whole edge block (gradient optional through `extra_params`)."""
    def color(pid):
        return {"id": pid, "type": "color", "label": pid, "default": [255, 255, 255]}
    params = [{"id": "transition_to", "type": "layer", "label": "Transition To"}, slider("progress"),
              {"id": "transition_dir", "type": "popup", "label": "Direction", "items": ["Off", "On"], "default": 1},
              check("auto_transition")]
    params += list(extra_params)
    params += [{"id": "bg", "type": "group", "label": "Border"}, slider("border_width"), color("border_color"),
               slider("border_opacity"), slider("border_softness"), slider("border_shift"),
               {"id": "bge", "type": "group_end"},
               {"id": "gg", "type": "group", "label": "Glow"}, slider("glow_amount"), slider("glow_width"),
               slider("glow_width_r"), slider("glow_width_g"), slider("glow_width_b"), color("glow_color"),
               slider("glow_noise"), slider("glow_noise_freq"), slider("glow_noise_speed"),
               {"id": "gge", "type": "group_end"}]
    fx = fx_with(*params)
    fx.update({"archetype": "two_input", "wipe_edge": True, "time_varying": True})
    fx.update(top)
    return fx


def grad():
    return [slider("grad_add"), {"id": "grad_angle", "type": "angle", "label": "Gradient Angle", "default": 90.0}]


class WipeEdge(unittest.TestCase):
    def fails(self, fx, needle):
        err = io.StringIO()
        with contextlib.redirect_stderr(err), self.assertRaises(SystemExit):
            gen.validate(fx, SUITE, ROOT)
        self.assertIn(needle, err.getvalue())

    def test_order_matches_the_cpp_slots(self):
        # aegl/include/aegl/wipe_effect.h: `kWE_<Name>, // <manifest id> ...` in WipeEdgeSlot order.
        text = (ROOT / "aegl" / "include" / "aegl" / "wipe_effect.h").read_text()
        body = text[text.index("enum WipeEdgeSlot"):text.index("kWipeEdgeSlots")]
        ids = [line.split("//")[1].split()[0] for line in body.splitlines() if line.strip().startswith("kWE_")]
        self.assertEqual(ids, gen.WIPE_EDGE_IDS)

    def test_indices_with_and_without_the_gradient(self):
        idx = gen.wipe_edge(wipe_fx())
        self.assertEqual(idx[:4], [3, 4, 0, 0])            # direction, auto; no gradient
        self.assertEqual(idx[4], 6)                        # border_width, after the Border group's start
        self.assertEqual(len(idx), len(gen.WIPE_EDGE_IDS))
        idx = gen.wipe_edge(wipe_fx(*grad()))
        self.assertEqual(idx[:4], [3, 4, 5, 6])

    def test_emitted_table_and_test_config(self):
        fx = wipe_fx(*grad())
        o1, n1, o2, n2 = gen.compute_flags(fx)
        h = gen.emit_header(fx, SUITE, o1, n1, o2, n2, 1, "u")
        self.assertIn("inline constexpr int kWipeEdgeIdx[18] = { 3, 4, 5, 6,", h)
        self.assertIn("PF_OutFlag2_I_MIX_GUID_DEPENDENCIES", h)
        self.assertIn("aegl::ParamType::GroupStart, \"Border\", 1,", h)
        self.assertIn("aegl::ParamType::GroupEnd, \"\", 0,", h)
        reg = gen.emit_registration(fx)
        self.assertIn("4,  // span_param: Auto Transition", reg)
        self.assertNotIn("span_param", gen.emit_registration(fx_with(slider("x"))))
        cfg = gen.emit_test_config(fx)
        self.assertIn("kDirParam = 3;", cfg)
        self.assertIn("kAutoParam = 4;", cfg)

    def test_ids_mean_nothing_without_the_key(self):
        fx = wipe_fx()
        del fx["wipe_edge"]
        self.assertIsNone(gen.wipe_edge(fx))
        o1, n1, o2, n2 = gen.compute_flags(fx)
        self.assertNotIn("kWipeEdgeIdx", gen.emit_header(fx, SUITE, o1, n1, o2, n2, 1, "u"))

    def test_rejects_bad_manifests(self):
        fx = wipe_fx()
        fx["time_varying"] = False
        self.fails(fx, "time_varying = true")
        fx = wipe_fx(slider("grad_add"))
        self.fails(fx, "'gradient' is all of")
        fx = wipe_fx()
        fx["params"] = [p for p in fx["params"] if p["id"] != "glow_noise"]
        self.fails(fx, "'glow' is all of")
        fx = wipe_fx()
        fx["params"] = [p for p in fx["params"] if p["id"] != "auto_transition"]
        self.fails(fx, "needs both")
        fx = wipe_fx()
        fx["params"][2]["items"] = ["a", "b", "c"]
        self.fails(fx, "exactly 2 items")
        fx = wipe_fx()
        fx["params"][3] = slider("auto_transition")
        self.fails(fx, "must be a checkbox")
        self.fails(wipe_fx(archetype="point"), "two_input")
        self.fails(wipe_fx(wipe_edge="yes"), "true or false")

    def test_groups(self):
        fx = wipe_fx()
        fx["params"] = [p for p in fx["params"] if p["id"] != "gge"]
        self.fails(fx, "never closed")
        fx = wipe_fx()
        fx["params"].insert(1, {"id": "stray", "type": "group_end"})
        self.fails(fx, "without an open group")
        fx = wipe_fx()
        fx["params"][4]["enabled_when"] = {"param": "auto_transition", "in": [0]}  # the Border group
        self.fails(fx, "group has no key 'enabled_when'")
        fx = wipe_fx()
        fx["params"][4]["default"] = 1
        self.fails(fx, "group has no key 'default'")
        fx = wipe_fx()
        fx["params"][4]["label"] = ""
        self.fails(fx, "needs a label")

    def test_shipped_wipes(self):
        # Every wipe on the shared engine carries the block, each with the gradient exactly where Sapphire has one
        # (plus the three whose directional band it supplies: bubble, diffuse, pointillize).
        with_grad = {"wipe_blob", "wipe_bubble", "wipe_cellular", "wipe_checker", "wipe_cloud", "wipe_diffuse",
                     "wipe_dots", "wipe_flux", "wipe_moire", "wipe_plasma", "wipe_pointillize", "wipe_rings",
                     "wipe_stripes", "wipe_tiles", "wipe_weave"}
        found = set()
        for m in sorted((ROOT / "effects").glob("*/effect.toml")):
            fx = gen.load_toml(m)
            idx = gen.wipe_edge(fx)
            if idx is None:
                continue
            found.add(fx["slug"])
            self.assertEqual(idx[2] > 0, fx["slug"] in with_grad, fx["slug"])
            ids = [p["id"] for p in fx["params"]]
            # appended after every pre-existing param: from transition_dir to the end is exactly the block, in order
            block = ["transition_dir", "auto_transition"] + (["grad_add", "grad_angle"] if idx[2] else []) + \
                ["border_group", "border_width", "border_color", "border_opacity", "border_softness", "border_shift",
                 "border_group_end", "glow_group", "glow_amount", "glow_width", "glow_width_r", "glow_width_g",
                 "glow_width_b", "glow_color", "glow_noise", "glow_noise_freq", "glow_noise_speed", "glow_group_end"]
            self.assertEqual(ids[ids.index("transition_dir"):], block, fx["slug"])
            # the neutral defaults a saved project reopens with (the wipe exactly as before)
            d = {p["id"]: p.get("default") for p in fx["params"]}
            self.assertEqual((d["transition_dir"], d["auto_transition"], d["border_width"], d["glow_amount"]),
                             (1, False, 0.0, 0.0), fx["slug"])
            if idx[2]:
                self.assertEqual(d["grad_add"], 0.0, fx["slug"])
            prog = next(p for p in fx["params"] if p["id"] == "progress")
            self.assertEqual(prog.get("enabled_when"), {"param": "auto_transition", "in": [0]}, fx["slug"])
        self.assertEqual(found, with_grad | {"wipe_circle", "wipe_clock", "wipe_line", "wipe_rect", "wipe_star",
                                             "wipe_wedge", "wipe_wedge2", "wipe_wedge4"})

if __name__ == "__main__":
    unittest.main(verbosity=2)
