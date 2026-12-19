#ifndef ZEPHYR_KERNEL_H_STUB
#define ZEPHYR_KERNEL_H_STUB

#include <stdint.h>

#define K_FOREVER 0

struct k_mutex {
  int locked;
};

static inline int k_mutex_init(struct k_mutex *mtx)
{
  mtx->locked = 0;
  return 0;
}

static inline int k_mutex_lock(struct k_mutex *mtx, int timeout)
{
  (void)timeout;
  mtx->locked = 1;
  return 0;
}

static inline int k_mutex_unlock(struct k_mutex *mtx)
{
  mtx->locked = 0;
  return 0;
}

uint32_t k_uptime_get_32(void);
void k_msleep(int32_t ms);

#endif
