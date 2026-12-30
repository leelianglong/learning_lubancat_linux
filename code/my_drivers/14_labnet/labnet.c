// SPDX-License-Identifier: GPL-2.0
// labnet: software net_device with a minimal simulated ARP peer.

#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/skbuff.h>
#include <linux/if_arp.h>
#include <linux/if_ether.h>

static struct net_device *labnet_dev;

/* Locally administered unicast MAC for the simulated remote peer. */
static const u8 labnet_peer_mac[ETH_ALEN] = {
	0x02, 0x00, 0x00, 0x00, 0x00, 0x01
};

/* Ethernet ARP payload for IPv4 over Ethernet. */
struct labnet_arp_pkt {
	struct arphdr hdr;
	u8 sha[ETH_ALEN];
	__be32 sip;
	u8 tha[ETH_ALEN];
	__be32 tip;
} __packed;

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

/*
 * If skb is an ARP request for IPv4 over Ethernet, rewrite it as an ARP
 * reply from labnet_peer_mac. Return true when rewritten.
 */
static bool labnet_make_arp_reply(struct sk_buff *skb)
{
	struct ethhdr *eth;
	struct labnet_arp_pkt *arp;
	u8 sender_mac[ETH_ALEN];
	__be32 sender_ip;
	__be32 target_ip;

	if (skb->len < sizeof(*eth) + sizeof(*arp))
		return false;

	eth = (struct ethhdr *)skb->data;
	if (eth->h_proto != htons(ETH_P_ARP))
		return false;

	arp = (struct labnet_arp_pkt *)(eth + 1);
	if (arp->hdr.ar_hrd != htons(ARPHRD_ETHER) ||
	    arp->hdr.ar_pro != htons(ETH_P_IP) ||
	    arp->hdr.ar_hln != ETH_ALEN ||
	    arp->hdr.ar_pln != 4 ||
	    arp->hdr.ar_op != htons(ARPOP_REQUEST))
		return false;

	ether_addr_copy(sender_mac, arp->sha);
	sender_ip = arp->sip;
	target_ip = arp->tip;

	/* Ethernet reply: peer -> original sender. */
	ether_addr_copy(eth->h_source, labnet_peer_mac);
	ether_addr_copy(eth->h_dest, sender_mac);

	/* ARP reply: sender/target fields swap and opcode becomes REPLY. */
	arp->hdr.ar_op = htons(ARPOP_REPLY);
	ether_addr_copy(arp->sha, labnet_peer_mac);
	arp->sip = target_ip;
	ether_addr_copy(arp->tha, sender_mac);
	arp->tip = sender_ip;

	return true;
}

static netdev_tx_t labnet_start_xmit(struct sk_buff *skb,
				     struct net_device *dev)
{
	unsigned int len = skb->len;

	/* The emulated link has no hardware checksum offload. */
	if (skb->ip_summed == CHECKSUM_PARTIAL &&
	    skb_checksum_help(skb)) {
		dev->stats.tx_dropped++;
		dev_kfree_skb(skb);
		return NETDEV_TX_OK;
	}

	dev->stats.tx_packets++;
	dev->stats.tx_bytes += len;

	/* Turn an outgoing ARP request into the reply we would receive. */
	labnet_make_arp_reply(skb);

	/* Deliver to the local RX stack. Ownership moves to netif_rx(). */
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
MODULE_DESCRIPTION("Software net_device with simulated ARP peer");