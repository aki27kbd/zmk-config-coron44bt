/* SPDX-License-Identifier: MIT */
/* Retain the Studio name while standard ZMK hold-tap captures and replays keys. */
#define DT_DRV_COMPAT coron44bt_z_shift
#include <zephyr/device.h>
#include <drivers/behavior.h>
#include <zmk/behavior.h>
#include <zmk/keymap.h>
#include "z_shift_tap.h"

struct z_shift_config {
    struct zmk_behavior_binding hold_tap;
    const struct device *tap;
};
struct z_shift_data { bool down; bool upper; };

static int pressed(struct zmk_behavior_binding *binding, struct zmk_behavior_binding_event event) {
    const struct device *dev = zmk_behavior_get_binding(binding->behavior_dev);
    const struct z_shift_config *cfg = dev->config;
    struct z_shift_data *data = dev->data;
    if (data->down) { return ZMK_BEHAVIOR_OPAQUE; }
    data->down = true;
    data->upper = z_shift_tap_take_double(cfg->tap, event);
    if (!data->upper) { return zmk_behavior_invoke_binding(&cfg->hold_tap, event, true); }
    return ZMK_BEHAVIOR_OPAQUE;
}
static int released(struct zmk_behavior_binding *binding, struct zmk_behavior_binding_event event) {
    const struct device *dev = zmk_behavior_get_binding(binding->behavior_dev);
    const struct z_shift_config *cfg = dev->config;
    struct z_shift_data *data = dev->data;
    if (!data->down) { return ZMK_BEHAVIOR_OPAQUE; }
    data->down = false;
    if (data->upper) {
        data->upper = false;
        z_shift_tap_release_double(cfg->tap, event);
        return ZMK_BEHAVIOR_OPAQUE;
    }
    /* Core hold-tap gives its tap binding the original press timestamp. */
    z_shift_tap_note_release(cfg->tap, event.timestamp);
    return zmk_behavior_invoke_binding(&cfg->hold_tap, event, false);
}
static const struct behavior_driver_api api = {
    .binding_pressed = pressed,
    .binding_released = released,
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)
    .get_parameter_metadata = zmk_behavior_get_empty_param_metadata,
#endif
};
#define Z_SHIFT_INST(n)                                                                            \
    BUILD_ASSERT(DT_INST_PROP_LEN(n, bindings) == 1, "Z_SHIFT requires one hold-tap binding");     \
    static struct z_shift_data data_##n;                                                           \
    static const struct z_shift_config config_##n = {                                              \
        .hold_tap = ZMK_KEYMAP_EXTRACT_BINDING(0, DT_DRV_INST(n)),                                  \
        .tap = DEVICE_DT_GET(DT_INST_PHANDLE(n, tap_resolver)),                                     \
    };                                                                                            \
    BEHAVIOR_DT_INST_DEFINE(n, NULL, NULL, &data_##n, &config_##n, POST_KERNEL,                     \
                            CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &api);
DT_INST_FOREACH_STATUS_OKAY(Z_SHIFT_INST)
