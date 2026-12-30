// SPDX-License-Identifier: GPL-2.0
// labnet: minimal software net_device for Linux network-driver basics.

#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>

static struct net_device *labnet_dev;

static int labnet_open(struct net_device *dev)
{
	netif_start_queue(dev);
	netif_carrier_on(dev);
	pr_info("labnet: %s up\n", dev->name);
	return 0;
}

static int labnet_stop(struct net_device *dev)
{
	netif_stop_queue(dev);
	netif_carrier_off(dev);
	pr_info("labnet: %s down\n", dev->name);
	return 0;
}

static netdev_tx_t labnet_start_xmit(struct sk_buff *skb,
				     struct net_device *dev)
{
	/*
	 * Milestone 1: there is no backend or receive path yet.
	 * Consume the skb and account for it as dropped.
	 */
	dev->stats.tx_dropped++;
	dev_kfree_skb(skb);
	return NETDEV_TX_OK;
}

static const struct net_device_ops labnet_ops = {
	.ndo_open       = labnet_open,
	.ndo_stop       = labnet_stop,
	.ndo_start_xmit = labnet_start_xmit,
};

static int __init labnet_init(void)
{
	int ret;

	labnet_dev = alloc_netdev(0, "labnet%d", NET_NAME_ENUM, ether_setup);
	if (!labnet_dev)
		return -ENOMEM;

	labnet_dev->netdev_ops = &labnet_ops;
	eth_hw_addr_random(labnet_dev);

	ret = register_netdev(labnet_dev);
	if (ret) {
		pr_err("labnet: register_netdev failed: %d\n", ret);
		free_netdev(labnet_dev);
		labnet_dev = NULL;
		return ret;
	}

	pr_info("labnet: registered %s mac %pM\n",
		labnet_dev->name, labnet_dev->dev_addr);
	return 0;
}

static void __exit labnet_exit(void)
{
	if (labnet_dev) {
		unregister_netdev(labnet_dev);
		free_netdev(labnet_dev);
		labnet_dev = NULL;
	}
	pr_info("labnet: unregistered\n");
}

module_init(labnet_init);
module_exit(labnet_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("LubanCat-2N learner");
MODULE_DESCRIPTION("Minimal software net_device for network driver study");