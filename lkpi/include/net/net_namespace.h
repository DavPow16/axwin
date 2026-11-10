/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef LKPI_NET_NET_NAMESPACE_H
#define LKPI_NET_NET_NAMESPACE_H

#include <linux/types.h>
#include <linux/err.h>
struct sock;
struct ns_common;
struct kobj_ns_type_operations;
/* One network namespace. genl_sock is the genetlink shim's endpoint. */
struct net { struct sock *genl_sock; void *user_ns; };
extern struct net init_net;
#define __net_init
#define __net_exit
#define __net_initdata
struct pernet_operations {
	int (*init)(struct net *net);
	void (*exit)(struct net *net);
	void (*pre_exit)(struct net *net);
};
/* One namespace that lives for the whole driver lifetime. */
static inline int register_pernet_device(struct pernet_operations *ops)
{ return ops->init ? ops->init(&init_net) : 0; }
static inline void unregister_pernet_device(struct pernet_operations *ops)
{ if (ops->exit) ops->exit(&init_net); }
#define register_pernet_subsys register_pernet_device
#define unregister_pernet_subsys unregister_pernet_device
static inline struct net *get_net(struct net *net) { return net; }
static inline void put_net(struct net *net) { (void)net; }
static inline struct net *get_net_ns_by_pid(int pid) { (void)pid; return ERR_PTR(-EOPNOTSUPP); }
static inline struct net *get_net_ns_by_fd(int fd) { (void)fd; return ERR_PTR(-EOPNOTSUPP); }
extern const struct kobj_ns_type_operations net_ns_type_operations;
#define to_ns_common(net) ((const struct ns_common *)(net))
#define read_pnet(p) (&init_net)
#define write_pnet(p, n) do { } while (0)
typedef struct { int dummy; } possible_net_t;
#define net_eq(a, b) ((a) == (b))
static inline struct net *dev_net(const void *dev) { (void)dev; return &init_net; }
#define dev_net_set(dev, net) do { } while (0)

#endif
