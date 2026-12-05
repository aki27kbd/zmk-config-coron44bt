/* SPDX-License-Identifier: MIT */
#define DT_DRV_COMPAT coron44bt_z_shift_tap
#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <drivers/behavior.h>
#include <zmk/behavior.h>
#include <zmk/keymap.h>
#include <zmk/event_manager.h>
#include <zmk/events/position_state_changed.h>
#include "z_shift_tap.h"

enum tap_phase { IDLE, TAP_HELD, TAP_PENDING, FLUSHED_HELD, UPPER_HELD };
struct tap_config {
    struct zmk_behavior_binding bindings[2];
    uint32_t double_ms;
};
struct tap_data {
    const struct device *dev;
    enum tap_phase phase;
    struct zmk_behavior_binding_event origin;
    int64_t deadline, release_timestamp;
    struct k_work_delayable timer;
};
K_MUTEX_DEFINE(z_shift_tap_mutex);

static int emit(const struct device *dev, unsigned index, bool down, int64_t timestamp) {
    const struct tap_config *cfg = dev->config;
    struct tap_data *data = dev->data;
    struct zmk_behavior_binding_event event = data->origin;
    event.timestamp = timestamp;
    return zmk_behavior_invoke_binding(&cfg->bindings[index], event, down);
}
static void flush(const struct device *dev, int64_t timestamp) {
    struct tap_data *data = dev->data;
    if (data->phase != TAP_PENDING && data->phase != TAP_HELD) { return; }
    data->phase = data->phase == TAP_HELD ? FLUSHED_HELD : IDLE;
    k_work_cancel_delayable(&data->timer);
    emit(dev, 0, true, timestamp);
    emit(dev, 0, false, timestamp);
}
static void timeout(struct k_work *work) {
    struct tap_data *data = CONTAINER_OF(k_work_delayable_from_work(work), struct tap_data, timer);
    k_mutex_lock(&z_shift_tap_mutex, K_FOREVER);
    if (data->phase == TAP_PENDING) {
        int64_t remaining = data->deadline - k_uptime_get();
        if (remaining > 0) { k_work_reschedule(&data->timer, K_MSEC(remaining)); }
        else { flush(data->dev, k_uptime_get()); }
    }
    k_mutex_unlock(&z_shift_tap_mutex);
}
bool z_shift_tap_take_double(const struct device *dev, struct zmk_behavior_binding_event event) {
    struct tap_data *data = dev->data;
    k_mutex_lock(&z_shift_tap_mutex, K_FOREVER);
    if (data->phase == TAP_PENDING && event.timestamp >= data->deadline) {
        flush(dev, event.timestamp);
    }
    bool take = data->phase == TAP_PENDING && data->origin.position == event.position;
    if (take) {
        data->phase = UPPER_HELD;
        k_work_cancel_delayable(&data->timer);
        emit(dev, 1, true, event.timestamp);
    }
    k_mutex_unlock(&z_shift_tap_mutex);
    return take;
}
void z_shift_tap_release_double(const struct device *dev, struct zmk_behavior_binding_event event) {
    struct tap_data *data = dev->data;
    k_mutex_lock(&z_shift_tap_mutex, K_FOREVER);
    if (data->phase == UPPER_HELD) {
        data->phase = IDLE;
        emit(dev, 1, false, event.timestamp);
    }
    k_mutex_unlock(&z_shift_tap_mutex);
}
void z_shift_tap_note_release(const struct device *dev, int64_t timestamp) {
    struct tap_data *data = dev->data;
    k_mutex_lock(&z_shift_tap_mutex, K_FOREVER);
    data->release_timestamp = timestamp;
    k_mutex_unlock(&z_shift_tap_mutex);
}
static int pressed(struct zmk_behavior_binding *binding, struct zmk_behavior_binding_event event) {
    const struct device *dev = zmk_behavior_get_binding(binding->behavior_dev);
    struct tap_data *data = dev->data;
    k_mutex_lock(&z_shift_tap_mutex, K_FOREVER);
    data->origin = event;
    data->phase = TAP_HELD;
    k_mutex_unlock(&z_shift_tap_mutex);
    return ZMK_BEHAVIOR_OPAQUE;
}
static int released(struct zmk_behavior_binding *binding, struct zmk_behavior_binding_event event) {
    const struct device *dev = zmk_behavior_get_binding(binding->behavior_dev);
    const struct tap_config *cfg = dev->config;
    struct tap_data *data = dev->data;
    k_mutex_lock(&z_shift_tap_mutex, K_FOREVER);
    if (data->phase == TAP_HELD) {
        data->phase = TAP_PENDING;
        data->deadline = data->release_timestamp + cfg->double_ms;
        k_work_reschedule(&data->timer, K_MSEC(MAX(data->deadline - k_uptime_get(), 1)));
    } else if (data->phase == FLUSHED_HELD) { data->phase = IDLE; }
    k_mutex_unlock(&z_shift_tap_mutex);
    return ZMK_BEHAVIOR_OPAQUE;
}
static void other_key(const struct device *dev, const struct zmk_position_state_changed *event) {
    struct tap_data *data = dev->data;
    if (!device_is_ready(dev)) { return; }
    k_mutex_lock(&z_shift_tap_mutex, K_FOREVER);
    if (data->origin.position != event->position) { flush(dev, event->timestamp); }
    k_mutex_unlock(&z_shift_tap_mutex);
}
static int position_listener(const zmk_event_t *eh) {
    const struct zmk_position_state_changed *event = as_zmk_position_state_changed(eh);
    if (event && event->state) {
#define OTHER(n) other_key(DEVICE_DT_INST_GET(n), event);
        DT_INST_FOREACH_STATUS_OKAY(OTHER)
#undef OTHER
    }
    return ZMK_EV_EVENT_BUBBLE;
}
ZMK_LISTENER(coron44bt_z_shift_tap, position_listener);
ZMK_SUBSCRIPTION(coron44bt_z_shift_tap, zmk_position_state_changed);
static int init(const struct device *dev) {
    struct tap_data *data = dev->data;
    data->dev = dev;
    data->origin.position = UINT32_MAX;
    k_work_init_delayable(&data->timer, timeout);
    return 0;
}
static const struct behavior_driver_api api = {
    .binding_pressed = pressed,
    .binding_released = released,
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)
    .get_parameter_metadata = zmk_behavior_get_empty_param_metadata,
#endif
};
#define TAP_INST(n)                                                                                \
    BUILD_ASSERT(DT_INST_PROP_LEN(n, bindings) == 2, "Z tap requires lowercase and uppercase");    \
    static struct tap_data data_##n;                                                              \
    static const struct tap_config config_##n = {                                                 \
        .bindings = {ZMK_KEYMAP_EXTRACT_BINDING(0, DT_DRV_INST(n)),                                \
                     ZMK_KEYMAP_EXTRACT_BINDING(1, DT_DRV_INST(n))},                               \
        .double_ms = DT_INST_PROP(n, double_tap_ms),                                                \
    };                                                                                            \
    BEHAVIOR_DT_INST_DEFINE(n, init, NULL, &data_##n, &config_##n, POST_KERNEL,                     \
                            CONFIG_KERNEL_INIT_PRIORITY_DEFAULT, &api);
DT_INST_FOREACH_STATUS_OKAY(TAP_INST)
