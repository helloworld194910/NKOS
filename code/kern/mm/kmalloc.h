#ifndef __KERN_MM_KMALLOC_H__
#define __KERN_MM_KMALLOC_H__

#include <defs.h>

#define KMALLOC_MAX_ORDER 10

void kmalloc_init(void);

void *kmalloc(size_t n);
void kfree(void *objp);

// 活跃块实际占用的字节数（含块头、内部描述符和分配取整）。
size_t kallocated(void);
// 分配器持有的物理页数，包含缓存的小对象页和活跃大块。
size_t kmalloc_pages(void);

#endif /* !__KERN_MM_KMALLOC_H__ */
