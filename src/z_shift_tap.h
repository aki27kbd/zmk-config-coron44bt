/* SPDX-License-Identifier: MIT */
#pragma once
#include <zephyr/device.h>
#include <zmk/behavior.h>
bool z_shift_tap_take_double(const struct device *dev, struct zmk_behavior_binding_event event);
void z_shift_tap_release_double(const struct device *dev, struct zmk_behavior_binding_event event);
void z_shift_tap_note_release(const struct device *dev, int64_t timestamp);
