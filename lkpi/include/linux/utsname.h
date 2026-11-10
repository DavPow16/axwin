/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_UTSNAME_H
#define LKPI_LINUX_UTSNAME_H

#define UTS_RELEASE "7.4.0-axwin"
struct new_utsname { char sysname[65], nodename[65], release[65], version[65], machine[65]; };
static inline struct new_utsname *init_utsname(void) { static struct new_utsname u = { "Windows", "axwin", UTS_RELEASE, "", "i686" }; return &u; }

#endif
