/*
 * Reboot instead of freezing when the firmware crashes.
 *
 * By default Zephyr halts the CPU forever after a fatal error (hard fault,
 * failed assert), so the dongle freezes until someone unplugs it. With
 * PROSPECTOR_REBOOT_ON_FATAL_ERROR the dongle reboots instead and is usable
 * again within a couple of seconds.
 *
 * Built outside the prospector_adapter shield, so a dongle without the display
 * can use it too.
 */

#include <zephyr/kernel.h>
#include <zephyr/fatal.h>
#include <zephyr/sys/reboot.h>

#include <zephyr/logging/log.h>
#include <zephyr/logging/log_ctrl.h>
LOG_MODULE_DECLARE(zmk, CONFIG_ZMK_LOG_LEVEL);

void k_sys_fatal_error_handler(unsigned int reason, const z_arch_esf_t *esf) {
    ARG_UNUSED(esf);

    LOG_PANIC();
    LOG_ERR("Fatal error %u, rebooting", reason);
    sys_reboot(SYS_REBOOT_COLD);
    CODE_UNREACHABLE;
}
