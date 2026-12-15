/* IRQ Binding Header for the X3D Toggle Project
 * `irq.h` - Header only
 */

#ifndef IRQ_H
#define IRQ_H

#include "libc.h" // IWYU pragma: keep

#define IRQ_STATE_DIR "/run/x3d-toggle"
#define IRQ_UDEV_RULES "/etc/udev/rules.d/99-x3d-irq.rules"
#define IRQ_BALANCER_STATE IRQ_STATE_DIR "/irqbalance_was_active"

#define IRQ_MAX_VECTORS 256

int irq_init(void);
int irq_bind_gpu(void);
int irq_steer_gpu_mask(const char *cpu_mask);
int irq_steer_gpu_for_mode(const char *target_mode, int no_irq);
int irq_gpu_audit(char *steering_out, size_t steering_sz,
                  int *irqbalance_active_out);
int irq_mask_parse_bits(const char *list, uint64_t words[4]);
int irq_bind_peripherals(void);
int irq_gen_udev(void);
int irq_teardown(void);
int irq_status(void);
int irq_format_summary(char *buf, size_t buf_sz);
int irq_watch_tick(void);
int irq_watch(void);

#endif /* IRQ_H */
