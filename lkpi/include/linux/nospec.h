/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_LINUX_NOSPEC_H
#define LKPI_LINUX_NOSPEC_H

#define array_index_nospec(index, size) ({ (void)(size); (index); })

#endif
