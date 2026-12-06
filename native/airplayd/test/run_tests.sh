#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs in the build image (make test).
set -e
./build/test/unit_test
python3 -I test/e2e.py build/test/airplayd
