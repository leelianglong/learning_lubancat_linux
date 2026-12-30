// SPDX-License-Identifier: GPL-2.0
// labnet: software net_device that loops transmitted skbs back to RX.

#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/skbuff.h>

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
	unsigned int len = skb->len;

	/* Loopback is software-only: finish partial checksums in software. */
	if (skb->ip_summed == CHECKSUM_PARTIAL &&
	    skb_checksum_help(skb)) {
		dev->stats.tx_dropped++;
		dev_kfree_skb(skb);
		return NETDEV_TX_OK;
	}

	dev->stats.tx_packets++;
	dev->stats.tx_bytes += len;

	/* Deliver the same frame to the local RX path. */
	skb->dev = dev;
	skb->protocol = eth_type_trans(skb, dev);

	if (netif_rx(skb) == NET_RX_DROP) {
		dev->stats.rx_dropped++;
	} else {
		dev->stats.rx_packets++;
		dev->stats.rx_bytes += len;
	}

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
MODULE_DESCRIPTION("Software net_device loopback for network driver study");