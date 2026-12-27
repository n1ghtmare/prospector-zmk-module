/*
 * Recover from firmware faults instead of freezing.
 *
 * By default Zephyr halts the CPU forever after a fatal error (hard fault,
 * stack overflow caught by the MPU, failed assert), so the dongle freezes until
 * someone unplugs it. The two options below turn that into an automatic reboot:
 *
 * - PROSPECTOR_REBOOT_ON_FATAL_ERROR overrides the fatal error handler to reboot.
 * - PROSPECTOR_WATCHDOG starts the hardware watchdog, which resets the chip when
 *   the firmware hangs without faulting (deadlock or busy loop). It is fed only
 *   while both the system work queue (key processing, BLE events) and the
 *   display work queue are still running.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/fatal.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/drivers/watchdog.h>

#include <zmk/display.h>

#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

#if IS_ENABLED(CONFIG_PROSPECTOR_REBOOT_ON_FATAL_ERROR)

void k_sys_fatal_error_handler(unsigned int reason, const z_arch_esf_t *esf) {
    ARG_UNUSED(esf);

    LOG_PANIC();
    LOG_ERR("Fatal error %u, rebooting", reason);
    sys_reboot(SYS_REBOOT_COLD);
    CODE_UNREACHABLE;
}

#endif /* CONFIG_PROSPECTOR_REBOOT_ON_FATAL_ERROR */

#if IS_ENABLED(CONFIG_PROSPECTOR_WATCHDOG)

#define WDT_FEED_PERIOD K_SECONDS(1)

static const struct device *const wdt_dev = DEVICE_DT_GET(DT_NODELABEL(wdt0));
static int wdt_channel = -1;

/* Set by the display work queue, cleared each time the watchdog is fed. */
static atomic_t display_alive = ATOMIC_INIT(1);

static void display_heartbeat_work_cb(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(display_heartbeat_work, display_heartbeat_work_cb);

static void wdt_feed_work_cb(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(wdt_feed_work, wdt_feed_work_cb);

static void display_heartbeat_work_cb(struct k_work *work) {
    ARG_UNUSED(work);

    atomic_set(&display_alive, 1);
    k_work_schedule_for_queue(zmk_display_work_q(), &display_heartbeat_work, WDT_FEED_PERIOD);
}

/* Runs on the system work queue. */
static void wdt_feed_work_cb(struct k_work *work) {
    ARG_UNUSED(work);

    if (atomic_cas(&display_alive, 1, 0)) {
        wdt_feed(wdt_dev, wdt_channel);
    }
    k_work_schedule(&wdt_feed_work, WDT_FEED_PERIOD);
}

static int prospector_watchdog_init(void) {
    if (!device_is_ready(wdt_dev)) {
        LOG_ERR("Watchdog device not ready");
        return -ENODEV;
    }

    const struct wdt_timeout_cfg cfg = {
        .window.min = 0,
        .window.max = CONFIG_PROSPECTOR_WATCHDOG_TIMEOUT_MS,
        .callback = NULL,
        .flags = WDT_FLAG_RESET_SOC,
    };

    wdt_channel = wdt_install_timeout(wdt_dev, &cfg);
    if (wdt_channel < 0) {
        LOG_ERR("Failed to install watchdog timeout (err %d)", wdt_channel);
        return wdt_channel;
    }

    /* Keep counting while the CPU idles, so a deadlock still trips it. */
    int err = wdt_setup(wdt_dev, WDT_OPT_PAUSE_HALTED_BY_DBG);
    if (err) {
        LOG_ERR("Failed to start watchdog (err %d)", err);
        return err;
    }

    k_work_schedule_for_queue(zmk_display_work_q(), &display_heartbeat_work, K_NO_WAIT);
    k_work_schedule(&wdt_feed_work, K_NO_WAIT);

    return 0;
}

/* After ZMK's display init, so the display work queue has started. */
SYS_INIT(prospector_watchdog_init, APPLICATION, 99);

#endif /* CONFIG_PROSPECTOR_WATCHDOG */
