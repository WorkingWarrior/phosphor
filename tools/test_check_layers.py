#!/usr/bin/env python3
"""Tests of tools/check_layers.py: allowed includes pass, and each forbidden direction is reported (and fails with
--strict).

  python3 tools/test_check_layers.py
"""
import contextlib, io, pathlib, sys, tempfile, unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import check_layers

ROOT = pathlib.Path(__file__).resolve().parent.parent


class CheckLayers(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = pathlib.Path(self.tmp.name)
        for f in ('hal/display.h', 'hal/touch.h', 'hal/codec/es8311.h', 'core/Str.h', 'core/net.h', 'app/radio.h',
                  'model/views.h', 'ui/theme/theme.h'):
            self.write('firmware/src/' + f, '#pragma once\n')
        self.write('firmware/main/device_api.h', '#pragma once\n')

    def tearDown(self):
        self.tmp.cleanup()

    def write(self, rel, text):
        p = self.root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text(text)

    def run_check(self, strict=True):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = check_layers.main((['--strict'] if strict else []) + ['--root', str(self.root)])
        return rc, out.getvalue()

    def assert_violation(self, rel, include, needle):
        self.write(rel, f'#include {include}\n')
        rc, out = self.run_check()
        self.assertEqual(rc, 1, out)
        self.assertIn(needle, out)
        rc, out = self.run_check(strict=False)
        self.assertEqual(rc, 0, out)  # report only

    def test_real_tree_reports_only(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(check_layers.main(['--root', str(ROOT)]), 0)
        self.assertIn('report only', out.getvalue())

    def test_allowed(self):
        self.write('firmware/src/app/alarm.cpp', '#include "../hal/display.h"\n#include "../core/net.h"\n#include <esp_timer.h>\n')
        self.write('firmware/src/model/nav.cpp', '#include "../app/radio.h"\n#include "../core/Str.h"\n#include <string>\n')
        self.write('firmware/src/ui/runtime/rt.cpp', '#include "lvgl.h"\n#include "../../hal/display.h"\n#include "../../model/views.h"\n')
        self.write('firmware/src/ui/screens/clock.cpp', '#include "lvgl.h"\n#include "../theme/theme.h"\n#include "../../core/Str.h"\n')
        self.write('firmware/main/main.cpp', '#include "../src/ui/theme/theme.h"\n#include "device_api.h"\n')
        rc, out = self.run_check()
        self.assertEqual(rc, 0, out)

    def test_hal_includes_core(self):
        self.assert_violation('firmware/src/hal/backlight.cpp', '"../core/net.h"', 'hal/ includes only')

    def test_core_includes_lvgl(self):
        self.assert_violation('firmware/src/core/net.cpp', '"lvgl.h"', 'core/ must not include')

    def test_app_includes_model(self):
        self.assert_violation('firmware/src/app/radio.cpp', '"../model/views.h"', 'app/ must not include')

    def test_app_includes_hal_internals(self):
        self.assert_violation('firmware/src/app/radio.cpp', '"../hal/codec/es8311.h"', 'only the hal/*.h interfaces')

    def test_model_includes_driver(self):
        self.assert_violation('firmware/src/model/nav.cpp', '<driver/gpio.h>', 'ESP-IDF driver headers')

    def test_ui_includes_app(self):
        self.assert_violation('firmware/src/ui/screens/radio.cpp', '"../../app/radio.h"', 'ui/ must not include')

    def test_runtime_includes_other_hal(self):
        self.assert_violation('firmware/src/ui/runtime/rt.cpp', '"../../hal/codec/es8311.h"', 'hal/display.h and hal/touch.h')

    def test_includes_main(self):
        self.assert_violation('firmware/src/core/x.cpp', '"../../main/device_api.h"', 'nothing includes firmware/main/')


if __name__ == '__main__':
    unittest.main()
