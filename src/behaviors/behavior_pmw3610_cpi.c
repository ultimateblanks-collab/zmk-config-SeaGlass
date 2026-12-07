/*
 * PMW3610 トラックボールの CPI を実行時に増減する ZMK behavior
 *
 * Zephyr 標準の PMW3610 入力ドライバ (zephyr/input/input_pmw3610.h) の
 * pmw3610_set_resolution() を呼び出して、センサーの解像度を直接切り替える。
 *
 * キーマップでの使い方:
 *   &cpi CPI_INC     CPI を cpi-step ぶん上げる（上限 cpi-max）
 *   &cpi CPI_DEC     CPI を cpi-step ぶん下げる（下限 cpi-min）
 *   &cpi CPI_RESET   起動時の CPI（センサーの res-cpi）に戻す
 */

#define DT_DRV_COMPAT zmk_behavior_pmw3610_cpi

#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include <zephyr/input/input_pmw3610.h>

#include <drivers/behavior.h>
#include <zmk/behavior.h>

#include <dt-bindings/zmk/pmw3610_cpi.h>

LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#if DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT)

/* PMW3610 の CPI は 200 刻み */
#define PMW3610_CPI_UNIT 200

#if DT_HAS_COMPAT_STATUS_OKAY(pixart_pmw3610)
#define SENSOR_NODE DT_COMPAT_GET_ANY_STATUS_OKAY(pixart_pmw3610)
#define SENSOR_DEV DEVICE_DT_GET(SENSOR_NODE)
#define SENSOR_DEFAULT_CPI DT_PROP_OR(SENSOR_NODE, res_cpi, 800)
#else
/* センサーが無い側（左手など）ではビルドだけ通し、実行時は何もしない */
#define SENSOR_DEV NULL
#define SENSOR_DEFAULT_CPI 800
#endif

struct behavior_pmw3610_cpi_config {
    uint16_t step;
    uint16_t min;
    uint16_t max;
};

struct behavior_pmw3610_cpi_data {
    uint16_t default_cpi;
    uint16_t current_cpi;
};

static int behavior_pmw3610_cpi_init(const struct device *dev) {
    const struct behavior_pmw3610_cpi_config *cfg = dev->config;
    struct behavior_pmw3610_cpi_data *data = dev->data;

    /* ドライバは 200 刻みに切り捨てるので、状態も同じ値に揃えておく */
    uint16_t cpi = (SENSOR_DEFAULT_CPI / PMW3610_CPI_UNIT) * PMW3610_CPI_UNIT;

    cpi = CLAMP(cpi, cfg->min, cfg->max);
    data->default_cpi = cpi;
    data->current_cpi = cpi;
    return 0;
}

static int on_pmw3610_cpi_binding_pressed(struct zmk_behavior_binding *binding,
                                          struct zmk_behavior_binding_event event) {
    const struct device *dev = zmk_behavior_get_binding(binding->behavior_dev);
    const struct behavior_pmw3610_cpi_config *cfg = dev->config;
    struct behavior_pmw3610_cpi_data *data = dev->data;
    const struct device *sensor = SENSOR_DEV;

    if (sensor == NULL || !device_is_ready(sensor)) {
        LOG_ERR("PMW3610 sensor is not available");
        return -ENODEV;
    }

    uint16_t next = data->current_cpi;

    switch (binding->param1) {
    case CPI_INC:
        next = MIN((uint32_t)data->current_cpi + cfg->step, cfg->max);
        break;
    case CPI_DEC:
        next = (data->current_cpi > cfg->min + cfg->step) ? data->current_cpi - cfg->step
                                                          : cfg->min;
        break;
    case CPI_RESET:
        next = data->default_cpi;
        break;
    default:
        LOG_ERR("Unknown CPI command: %d", binding->param1);
        return -ENOTSUP;
    }

    if (next == data->current_cpi) {
        LOG_INF("PMW3610 CPI stays at %d", data->current_cpi);
        return ZMK_BEHAVIOR_OPAQUE;
    }

    int ret = pmw3610_set_resolution(sensor, next);

    if (ret < 0) {
        LOG_ERR("Failed to set PMW3610 CPI to %d: %d", next, ret);
        return ret;
    }

    data->current_cpi = next;
    LOG_INF("PMW3610 CPI set to %d", next);
    return ZMK_BEHAVIOR_OPAQUE;
}

static int on_pmw3610_cpi_binding_released(struct zmk_behavior_binding *binding,
                                           struct zmk_behavior_binding_event event) {
    return ZMK_BEHAVIOR_OPAQUE;
}

#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)

/* ZMK Studio からキーに割り当てられるようにするためのパラメータ情報 */
static const struct behavior_parameter_value_metadata param1_values[] = {
    {
        .display_name = "CPI Up",
        .type = BEHAVIOR_PARAMETER_VALUE_TYPE_VALUE,
        .value = CPI_INC,
    },
    {
        .display_name = "CPI Down",
        .type = BEHAVIOR_PARAMETER_VALUE_TYPE_VALUE,
        .value = CPI_DEC,
    },
    {
        .display_name = "CPI Reset",
        .type = BEHAVIOR_PARAMETER_VALUE_TYPE_VALUE,
        .value = CPI_RESET,
    },
};

static const struct behavior_parameter_metadata_set metadata_set = {
    .param1_values = param1_values,
    .param1_values_len = ARRAY_SIZE(param1_values),
};

static const struct behavior_parameter_metadata_set metadata_sets[] = {metadata_set};

static const struct behavior_parameter_metadata metadata = {
    .sets_len = ARRAY_SIZE(metadata_sets),
    .sets = metadata_sets,
};

#endif /* CONFIG_ZMK_BEHAVIOR_METADATA */

static const struct behavior_driver_api behavior_pmw3610_cpi_driver_api = {
    /* トラックボールは中央側（右手）に接続されている */
    .locality = BEHAVIOR_LOCALITY_CENTRAL,
    .binding_pressed = on_pmw3610_cpi_binding_pressed,
    .binding_released = on_pmw3610_cpi_binding_released,
#if IS_ENABLED(CONFIG_ZMK_BEHAVIOR_METADATA)
    .parameter_metadata = &metadata,
#endif
};

#define PMW3610_CPI_INST(n)                                                                        \
    BUILD_ASSERT(DT_INST_PROP(n, cpi_min) <= DT_INST_PROP(n, cpi_max),                             \
                 "cpi-min must not be greater than cpi-max");                                      \
    static struct behavior_pmw3610_cpi_data behavior_pmw3610_cpi_data_##n = {};                    \
    static const struct behavior_pmw3610_cpi_config behavior_pmw3610_cpi_config_##n = {            \
        .step = DT_INST_PROP(n, cpi_step),                                                         \
        .min = DT_INST_PROP(n, cpi_min),                                                           \
        .max = DT_INST_PROP(n, cpi_max),                                                           \
    };                                                                                             \
    BEHAVIOR_DT_INST_DEFINE(n, behavior_pmw3610_cpi_init, NULL, &behavior_pmw3610_cpi_data_##n,    \
                            &behavior_pmw3610_cpi_config_##n, POST_KERNEL,                         \
                            CONFIG_KERNEL_INIT_PRIORITY_DEFAULT,                                   \
                            &behavior_pmw3610_cpi_driver_api);

DT_INST_FOREACH_STATUS_OKAY(PMW3610_CPI_INST)

#endif /* DT_HAS_COMPAT_STATUS_OKAY(DT_DRV_COMPAT) */
