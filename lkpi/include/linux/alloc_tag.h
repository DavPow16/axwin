/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_ALLOC_TAG_H
#define LKPI_LINUX_ALLOC_TAG_H
/* No allocation profiling: the *_noprof functions are the allocators. */
struct alloc_tag;
#define alloc_hooks(_do_alloc) (_do_alloc)
#define alloc_hooks_tag(_tag, _do_alloc) (_do_alloc)	/* _tag not evaluated */
#define alloc_tag_record(p) do { } while (0)
#define get_current_alloc_tag() NULL
#define kvmalloc_noprof kvmalloc
#endif
