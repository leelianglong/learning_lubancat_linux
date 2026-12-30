// SPDX-License-Identifier: GPL-2.0
// labnet: software net_device with a minimal simulated ARP/ICMP peer.

#include <linux/module.h>
#include <linux/netdevice.h>
#include <linux/etherdevice.h>
#include <linux/skbuff.h>
#include <linux/if_arp.h>
#include <linux/if_ether.h>
#include <linux/ip.h>
#include <linux/icmp.h>
#include <linux/in.h>
#include <net/ip.h>
#include <net/checksum.h>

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

	ether_addr_copy(eth->h_source, labnet_peer_mac);
	ether_addr_copy(eth->h_dest, sender_mac);

	arp->hdr.ar_op = htons(ARPOP_REPLY);
	ether_addr_copy(arp->sha, labnet_peer_mac);
	arp->sip = target_ip;
	ether_addr_copy(arp->tha, sender_mac);
	arp->tip = sender_ip;

	return true;
}

static bool labnet_make_icmp_reply(struct sk_buff *skb)
{
	struct ethhdr *eth;
	struct iphdr *iph;
	struct icmphdr *icmp;
	unsigned int ihl_bytes;
	unsigned int total_len;
	unsigned int icmp_len;
	__be32 old_saddr;
	__be32 old_daddr;
	u8 old_source[ETH_ALEN];

	if (skb->len < sizeof(*eth) + sizeof(*iph))
		return false;

	eth = (struct ethhdr *)skb->data;
	if (eth->h_proto != htons(ETH_P_IP))
		return false;

	iph = (struct iphdr *)(eth + 1);
	if (iph->version != 4 || iph->ihl < 5)
		return false;
	if (iph->protocol != IPPROTO_ICMP)
		return false;

	ihl_bytes = iph->ihl * 4;
	total_len = ntohs(iph->tot_len);
	if (total_len < ihl_bytes + sizeof(*icmp))
		return false;
	if (skb->len < ETH_HLEN + total_len)
		return false;

	/* Keep this milestone to simple unfragmented ICMP packets. */
	if (ntohs(iph->frag_off) & (IP_MF | IP_OFFSET))
		return false;

	icmp = (struct icmphdr *)((u8 *)iph + ihl_bytes);
	if (icmp->type != ICMP_ECHO || icmp->code != 0)
		return false;

	/* Swap addresses: this turns the sender into the simulated peer. */
	old_saddr = iph->saddr;
	old_daddr = iph->daddr;
	ether_addr_copy(old_source, eth->h_source);

	ether_addr_copy(eth->h_source, labnet_peer_mac);
	ether_addr_copy(eth->h_dest, old_source);

	iph->saddr = old_daddr;
	iph->daddr = old_saddr;

	/* Addresses changed, so rebuild the IPv4 header checksum. */
	iph->check = 0;
	iph->check = ip_fast_csum((const void *)iph, iph->ihl);

	/* Rebuild ICMP checksum after changing Echo Request to Echo Reply. */
	icmp_len = total_len - ihl_bytes;
	icmp->type = ICMP_ECHOREPLY;
	icmp->code = 0;
	icmp->checksum = 0;
	icmp->checksum = csum_fold(csum_partial(icmp, icmp_len, 0));

	skb->ip_summed = CHECKSUM_NONE;
	skb->csum = 0;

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

	/*
	 * Emulate a very small remote peer:
	 *   ARP request -> ARP reply
	 *   ICMP Echo Request -> ICMP Echo Reply
	 * Other packets are looped back unchanged.
	 */
	if (!labnet_make_arp_reply(skb))
		labnet_make_icmp_reply(skb);

	/* Deliver to local RX stack; ownership moves to netif_rx(). */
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
MODULE_DESCRIPTION("Software net_device with simulated ARP/ICMP peer");