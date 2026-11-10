/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_NET_SCM_H
#define LKPI_NET_SCM_H

#include <linux/types.h>
typedef struct { u32 val; } kuid_t;
typedef struct { u32 val; } kgid_t;
struct scm_creds { u32 pid; kuid_t uid; kgid_t gid; };

#endif
