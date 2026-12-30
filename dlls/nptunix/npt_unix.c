#if 0
#pragma makedep unix
#endif
/*
 * Copyright 2026 Turing Software LLC
 * SPDX-License-Identifier: MIT
 *
 * Unix side of the Wine unixlib (mmdevapi helper-builtin pattern):
 * built as a plain ELF .so paired with nptunix.dll.  This file holds
 * the basic POSIX wrappers and the dispatch table; WSI and virtgpu
 * handlers live in npt_unix_wsi.c / npt_unix_virtgpu.c.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include "npt_display.h"
#include "npt_unix_internal.h"
#include "npt_unixlib.h"

static NTSTATUS npt_do_connect(void *args)
{
   struct npt_unix_connect_params *p = args;
   int s = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
   if (s < 0) { p->result_fd = -errno; return STATUS_SUCCESS; }

   struct sockaddr_un un;
   memset(&un, 0, sizeof(un));
   un.sun_family = AF_UNIX;
   snprintf(un.sun_path, sizeof(un.sun_path), "%s", p->path);

   if (connect(s, (struct sockaddr *)&un, sizeof(un)) < 0) {
      int e = errno; close(s); p->result_fd = -e;
      return STATUS_SUCCESS;
   }
   p->result_fd = s;
   return STATUS_SUCCESS;
}

static NTSTATUS npt_do_read(void *args)
{
   struct npt_unix_rw_params *p = args;
   p->result = read(p->fd, p->buf, p->size);
   return STATUS_SUCCESS;
}

static NTSTATUS npt_do_write(void *args)
{
   struct npt_unix_rw_params *p = args;
   p->result = write(p->fd, p->buf, p->size);
   return STATUS_SUCCESS;
}

static NTSTATUS npt_do_close(void *args)
{
   struct npt_unix_close_params *p = args;
   close(p->fd);
   return STATUS_SUCCESS;
}

static NTSTATUS npt_do_dup(void *args)
{
   struct npt_unix_dup_params *p = args;
   p->result = (p->fd >= 0) ? dup(p->fd) : -1;
   return STATUS_SUCCESS;
}

static NTSTATUS npt_do_wait_fd(void *args)
{
   struct npt_unix_wait_fd_params *p = args;
   struct pollfd pfd = { .fd = p->fd, .events = POLLIN, .revents = 0 };
   int ret;
   do { ret = poll(&pfd, 1, p->timeout_ms); } while (ret < 0 && errno == EINTR);
   p->result = ret;
   return STATUS_SUCCESS;
}

static NTSTATUS npt_do_receive_fd(void *args)
{
   struct npt_unix_receive_fd_params *p = args;
   char cmsg_buf[CMSG_SPACE(sizeof(int))];
   char dummy;
   struct iovec iov = { .iov_base = &dummy, .iov_len = 1 };
   struct msghdr msg = {
      .msg_iov = &iov, .msg_iovlen = 1,
      .msg_control = cmsg_buf, .msg_controllen = sizeof(cmsg_buf),
   };
   if (recvmsg(p->sock_fd, &msg, 0) < 0) {
      p->result_fd = -1; return STATUS_SUCCESS;
   }
   struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
   p->result_fd = (c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
                  ? *(int *)CMSG_DATA(c) : -1;
   return STATUS_SUCCESS;
}

static NTSTATUS npt_do_mmap(void *args)
{
   struct npt_unix_mmap_params *p = args;
   void *r = mmap(NULL, p->size, PROT_READ | PROT_WRITE, MAP_SHARED, p->fd, 0);
   p->result_ptr = (r == MAP_FAILED) ? NULL : r;
   return STATUS_SUCCESS;
}

static NTSTATUS npt_do_munmap(void *args)
{
   struct npt_unix_munmap_params *p = args;
   munmap(p->addr, p->size);
   return STATUS_SUCCESS;
}

static NTSTATUS npt_do_enumerate_outputs(void *args)
{
   struct npt_unix_enumerate_outputs_params *p = args;
   bool expose_all_modes = p->expose_all_modes != 0;
   memset(&p->list, 0, sizeof(p->list));
   (void)npt_enumerate_outputs(&p->list, expose_all_modes);
   return STATUS_SUCCESS;
}

/* ---------------------------------------------------------------------
 * Process-wide singleton state.  The unixlib is loaded once per Wine
 * process and its static data is shared across all PE DLLs (d3d11.dll,
 * dxgi.dll) that use it, so this is the natural home for the
 * npt_device singleton.  See struct npt_unix_singleton_*_params in
 * npt_unixlib.h for the protocol.
 * --------------------------------------------------------------------- */
static pthread_mutex_t g_singleton_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_singleton_cond = PTHREAD_COND_INITIALIZER;
static void *g_singleton_device;
static uint32_t g_singleton_use_count;
static int g_singleton_creating;

static NTSTATUS npt_do_singleton_acquire(void *args)
{
   struct npt_unix_singleton_acquire_params *p = args;
   pthread_mutex_lock(&g_singleton_lock);
   while (g_singleton_creating)
      pthread_cond_wait(&g_singleton_cond, &g_singleton_lock);
   if (g_singleton_device) {
      g_singleton_use_count++;
      p->device_out = g_singleton_device;
      p->won_creation = 0;
   } else {
      g_singleton_creating = 1;
      p->device_out = NULL;
      p->won_creation = 1;
   }
   pthread_mutex_unlock(&g_singleton_lock);
   return STATUS_SUCCESS;
}

static NTSTATUS npt_do_singleton_publish(void *args)
{
   struct npt_unix_singleton_publish_params *p = args;
   pthread_mutex_lock(&g_singleton_lock);
   if (p->success) {
      g_singleton_device = p->device;
      g_singleton_use_count = 1;
   }
   g_singleton_creating = 0;
   pthread_cond_broadcast(&g_singleton_cond);
   pthread_mutex_unlock(&g_singleton_lock);
   return STATUS_SUCCESS;
}

static NTSTATUS npt_do_singleton_release(void *args)
{
   struct npt_unix_singleton_release_params *p = args;
   p->device_out = NULL;
   pthread_mutex_lock(&g_singleton_lock);
   if (g_singleton_use_count > 0 && --g_singleton_use_count == 0) {
      p->device_out = g_singleton_device;
      g_singleton_device = NULL;
   }
   pthread_mutex_unlock(&g_singleton_lock);
   return STATUS_SUCCESS;
}

/* ---------------------------------------------------------------------
 * Process-wide guest object id allocator.  See struct
 * npt_unix_alloc_obj_id_params in npt_unixlib.h.
 * --------------------------------------------------------------------- */
static pthread_mutex_t g_obj_id_lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t g_obj_id_next = 1;  /* 0 is reserved for "no object" */

static NTSTATUS npt_do_alloc_obj_id(void *args)
{
   struct npt_unix_alloc_obj_id_params *p = args;
   pthread_mutex_lock(&g_obj_id_lock);
   p->result_id = g_obj_id_next++;
   pthread_mutex_unlock(&g_obj_id_lock);
   return STATUS_SUCCESS;
}

extern NTSTATUS npt_do_wsi_init(void *);
extern NTSTATUS npt_do_wsi_present(void *);
extern NTSTATUS npt_do_wsi_destroy(void *);
extern NTSTATUS npt_do_wsi_drain(void *);
extern NTSTATUS npt_do_virtgpu_open(void *);
extern NTSTATUS npt_do_virtgpu_getparam(void *);
extern NTSTATUS npt_do_virtgpu_get_caps(void *);
extern NTSTATUS npt_do_virtgpu_context_init(void *);
extern NTSTATUS npt_do_virtgpu_create_blob(void *);
extern NTSTATUS npt_do_virtgpu_map(void *);
extern NTSTATUS npt_do_virtgpu_execbuffer(void *);
extern NTSTATUS npt_do_virtgpu_gem_close(void *);
extern NTSTATUS npt_do_virtgpu_prime_handle_to_fd(void *);

DECLSPEC_EXPORT const unixlib_entry_t __wine_unix_call_funcs[] = {
   npt_do_connect,
   npt_do_read,
   npt_do_write,
   npt_do_close,
   npt_do_receive_fd,
   npt_do_mmap,
   npt_do_munmap,
   npt_do_wait_fd,
   npt_do_wsi_init,
   npt_do_wsi_present,
   npt_do_wsi_destroy,
   npt_do_wsi_drain,
   npt_do_virtgpu_open,
   npt_do_virtgpu_getparam,
   npt_do_virtgpu_get_caps,
   npt_do_virtgpu_context_init,
   npt_do_virtgpu_create_blob,
   npt_do_virtgpu_map,
   npt_do_virtgpu_execbuffer,
   npt_do_virtgpu_gem_close,
   npt_do_virtgpu_prime_handle_to_fd,
   npt_do_enumerate_outputs,
   npt_do_dup,
   npt_do_singleton_acquire,
   npt_do_singleton_publish,
   npt_do_singleton_release,
   npt_do_alloc_obj_id,
};

#ifdef _WIN64
#error "npt_unix.c is a 64-bit Linux unixlib"
#endif

/* ---------------------------------------------------------------------
 * Wine New-WoW64 thunks (__wine_unix_call_wow64_funcs)
 *
 * 32-bit Windows PE DLLs (i386-windows d3d11.dll / dxgi.dll / d3d12.dll)
 * pass structs whose pointer fields are 32-bit addresses while uint64_t
 * fields remain 8-byte aligned (i686-w64-mingw32 ABI). Structs without
 * pointers share identical layouts and dispatch directly to the 64-bit
 * handlers above.
 * --------------------------------------------------------------------- */

#ifndef MAP_32BIT
#define MAP_32BIT 0x40
#endif

struct wow64_npt_unix_connect_params {
   uint32_t path;
   int result_fd;
};

struct wow64_npt_unix_rw_params {
   int fd;
   uint32_t buf;
   uint64_t size;
   int64_t result;
};

struct wow64_npt_unix_mmap_params {
   uint64_t size;
   int fd;
   uint32_t result_ptr;
};

struct wow64_npt_unix_munmap_params {
   uint32_t addr;
   uint32_t pad;
   uint64_t size;
};

struct wow64_npt_unix_virtgpu_get_caps_params {
   int fd;
   uint32_t cap_set_id;
   uint32_t cap_set_ver;
   uint32_t capset;
   uint32_t size;
   int result;
};

struct wow64_npt_unix_virtgpu_map_params {
   int fd;
   uint32_t gem_handle;
   uint64_t size;
   uint32_t result_ptr;
   uint32_t pad;
};

struct wow64_npt_unix_virtgpu_execbuffer_params {
   int fd;
   uint32_t flags;
   uint32_t size;
   uint32_t command;
   uint32_t ring_idx;
   int fence_fd;
   int result;
   uint32_t wait_for_fence;
};

struct wow64_npt_unix_singleton_acquire_params {
   uint32_t device_out;
   uint32_t won_creation;
   uint32_t pad;
};

struct wow64_npt_unix_singleton_publish_params {
   uint32_t device;
   uint32_t success;
   uint32_t pad;
};

struct wow64_npt_unix_singleton_release_params {
   uint32_t device_out;
   uint32_t pad0, pad1;
};

static NTSTATUS wow64_npt_do_connect(void *args)
{
   struct wow64_npt_unix_connect_params *p32 = args;
   struct npt_unix_connect_params p64 = {
      .path = (const char *)(uintptr_t)p32->path,
      .result_fd = -1,
   };
   NTSTATUS st = npt_do_connect(&p64);
   p32->result_fd = p64.result_fd;
   return st;
}

static NTSTATUS wow64_npt_do_read(void *args)
{
   struct wow64_npt_unix_rw_params *p32 = args;
   struct npt_unix_rw_params p64 = {
      .fd = p32->fd,
      .buf = (void *)(uintptr_t)p32->buf,
      .size = p32->size,
      .result = -1,
   };
   NTSTATUS st = npt_do_read(&p64);
   p32->result = p64.result;
   return st;
}

static NTSTATUS wow64_npt_do_write(void *args)
{
   struct wow64_npt_unix_rw_params *p32 = args;
   struct npt_unix_rw_params p64 = {
      .fd = p32->fd,
      .buf = (void *)(uintptr_t)p32->buf,
      .size = p32->size,
      .result = -1,
   };
   NTSTATUS st = npt_do_write(&p64);
   p32->result = p64.result;
   return st;
}

static NTSTATUS wow64_npt_do_mmap(void *args)
{
   struct wow64_npt_unix_mmap_params *p32 = args;
   static unsigned int cursor;
   const uintptr_t limit = 0x100000000ULL;
   const uintptr_t base = 0x80000000ULL, step = 0x04000000ULL;
   const unsigned int slots = (0xE8000000ULL - base) / step;
   unsigned int start;
   void *r;

   p32->result_ptr = 0;
   if (!p32->size || p32->size >= limit)
      return STATUS_SUCCESS;

   r = mmap(NULL, p32->size, PROT_READ | PROT_WRITE,
            MAP_SHARED | MAP_32BIT, p32->fd, 0);
   if (r != MAP_FAILED && (!r || (uintptr_t)r > limit - p32->size)) {
      munmap(r, p32->size);
      r = MAP_FAILED;
   } else if (r == MAP_FAILED && errno != ENOMEM && errno != EAGAIN) {
      /* An invalid descriptor or protection failure cannot be fixed by
       * searching a different address range. */
      return STATUS_SUCCESS;
   }
   if (r == MAP_FAILED) {
      /* Hints only. Start after the last successful slot and wrap once.
       * The kernel may ignore a hint, so validate the entire returned span. */
      start = __atomic_load_n(&cursor, __ATOMIC_RELAXED);
      for (unsigned int i = 0; i < slots; ++i) {
         const unsigned int slot = (start + i) % slots;
         const uintptr_t hint = base + slot * step;
         void *cand = mmap((void *)hint, p32->size, PROT_READ | PROT_WRITE,
                           MAP_SHARED, p32->fd, 0);
         if (cand == MAP_FAILED) {
            if (errno != ENOMEM && errno != EAGAIN)
               break;
            continue;
         }
         if (cand && (uintptr_t)cand <= limit - p32->size) {
            __atomic_store_n(&cursor, (slot + 1) % slots, __ATOMIC_RELAXED);
            r = cand;
            break;
         }
         munmap(cand, p32->size);
      }
      if (r == MAP_FAILED)
         return STATUS_SUCCESS;
   }
   p32->result_ptr = (uint32_t)(uintptr_t)r;
   return STATUS_SUCCESS;
}

static NTSTATUS wow64_npt_do_munmap(void *args)
{
   struct wow64_npt_unix_munmap_params *p32 = args;
   if (p32->addr)
      munmap((void *)(uintptr_t)p32->addr, p32->size);
   return STATUS_SUCCESS;
}

static NTSTATUS wow64_npt_do_virtgpu_get_caps(void *args)
{
   struct wow64_npt_unix_virtgpu_get_caps_params *p32 = args;
   struct npt_unix_virtgpu_get_caps_params p64 = {
      .fd = p32->fd,
      .cap_set_id = p32->cap_set_id,
      .cap_set_ver = p32->cap_set_ver,
      .capset = (void *)(uintptr_t)p32->capset,
      .size = p32->size,
      .result = -ENOSYS,
   };
   NTSTATUS st = npt_do_virtgpu_get_caps(&p64);
   p32->result = p64.result;
   return st;
}

static NTSTATUS wow64_npt_do_virtgpu_map(void *args)
{
   struct wow64_npt_unix_virtgpu_map_params *p32 = args;
   struct npt_unix_virtgpu_map_params p64 = {
      .fd = p32->fd,
      .gem_handle = p32->gem_handle,
      .size = p32->size,
      .result_ptr = NULL,
   };
   NTSTATUS st = npt_do_virtgpu_map(&p64);
   if (p64.result_ptr && (uintptr_t)p64.result_ptr + p32->size <= 0x100000000ULL)
      p32->result_ptr = (uint32_t)(uintptr_t)p64.result_ptr;
   else
      p32->result_ptr = 0;
   return st;
}

static NTSTATUS wow64_npt_do_virtgpu_execbuffer(void *args)
{
   struct wow64_npt_unix_virtgpu_execbuffer_params *p32 = args;
   struct npt_unix_virtgpu_execbuffer_params p64 = {
      .fd = p32->fd,
      .flags = p32->flags,
      .size = p32->size,
      .command = (const void *)(uintptr_t)p32->command,
      .ring_idx = p32->ring_idx,
      .fence_fd = -1,
      .result = -ENOSYS,
      .wait_for_fence = p32->wait_for_fence,
   };
   NTSTATUS st = npt_do_virtgpu_execbuffer(&p64);
   p32->fence_fd = p64.fence_fd;
   p32->result = p64.result;
   return st;
}

static NTSTATUS wow64_npt_do_singleton_acquire(void *args)
{
   struct wow64_npt_unix_singleton_acquire_params *p32 = args;
   struct npt_unix_singleton_acquire_params p64 = { 0 };
   NTSTATUS st = npt_do_singleton_acquire(&p64);
   p32->device_out = (uint32_t)(uintptr_t)p64.device_out;
   p32->won_creation = p64.won_creation;
   return st;
}

static NTSTATUS wow64_npt_do_singleton_publish(void *args)
{
   struct wow64_npt_unix_singleton_publish_params *p32 = args;
   struct npt_unix_singleton_publish_params p64 = {
      .device = (void *)(uintptr_t)p32->device,
      .success = p32->success,
   };
   return npt_do_singleton_publish(&p64);
}

static NTSTATUS wow64_npt_do_singleton_release(void *args)
{
   struct wow64_npt_unix_singleton_release_params *p32 = args;
   struct npt_unix_singleton_release_params p64 = { 0 };
   NTSTATUS st = npt_do_singleton_release(&p64);
   p32->device_out = (uint32_t)(uintptr_t)p64.device_out;
   return st;
}

DECLSPEC_EXPORT const unixlib_entry_t __wine_unix_call_wow64_funcs[] = {
   wow64_npt_do_connect,
   wow64_npt_do_read,
   wow64_npt_do_write,
   npt_do_close,
   npt_do_receive_fd,
   wow64_npt_do_mmap,
   wow64_npt_do_munmap,
   npt_do_wait_fd,
   npt_do_wsi_init,
   npt_do_wsi_present,
   npt_do_wsi_destroy,
   npt_do_wsi_drain,
   npt_do_virtgpu_open,
   npt_do_virtgpu_getparam,
   wow64_npt_do_virtgpu_get_caps,
   npt_do_virtgpu_context_init,
   npt_do_virtgpu_create_blob,
   wow64_npt_do_virtgpu_map,
   wow64_npt_do_virtgpu_execbuffer,
   npt_do_virtgpu_gem_close,
   npt_do_virtgpu_prime_handle_to_fd,
   npt_do_enumerate_outputs,
   npt_do_dup,
   wow64_npt_do_singleton_acquire,
   wow64_npt_do_singleton_publish,
   wow64_npt_do_singleton_release,
   npt_do_alloc_obj_id,
};
