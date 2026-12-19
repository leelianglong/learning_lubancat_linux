// SPDX-License-Identifier: GPL-2.0
#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/of.h>
#include <linux/miscdevice.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/delay.h>

#define LABSSD_FB_SIZE	(128 * 8)	/* 128x64 单色，8 页 */

/* SSD1306 的控制字节：0x00 后跟命令，0x40 后跟显示数据 */
#define SSD_CTRL_CMD	0x00
#define SSD_CTRL_DATA	0x40

struct labssd {
	struct i2c_client	*client;
	struct miscdevice	mdev;
	struct mutex		lock;		/* 串行化 I2C 访问 */
	u8			fb[LABSSD_FB_SIZE];
};

/*
 * 一次 I2C 传输 = 1 个控制字节 + 最多 128 字节负载。
 * i2c_master_send 返回实际写入字节数（不是消息条数）。
 */
static int ssd_send(struct labssd *ssd, u8 ctrl, const u8 *buf, int len)
{
	u8 tmp[1 + 128];
	int chunk, ret;

	mutex_lock(&ssd->lock);
	while (len > 0) {
		chunk = min(len, 128);
		tmp[0] = ctrl;
		memcpy(tmp + 1, buf, chunk);
		ret = i2c_master_send(ssd->client, tmp, chunk + 1);
		if (ret != chunk + 1) {
			mutex_unlock(&ssd->lock);
			dev_err(&ssd->client->dev,
				"i2c write failed: %d (want %d)\n",
				ret, chunk + 1);
			return ret < 0 ? ret : -EIO;
		}
		buf += chunk;
		len -= chunk;
	}
	mutex_unlock(&ssd->lock);
	return 0;
}

static int ssd_cmd(struct labssd *ssd, const u8 *cmd, int len)
{
	return ssd_send(ssd, SSD_CTRL_CMD, cmd, len);
}

/* 把整块显存刷到屏上：水平寻址模式下，一次 64 行连续写入 */
static int ssd_flush(struct labssd *ssd)
{
	static const u8 window[] = {
		0x21, 0x00, 0x7f,	/* 列地址 0..127 */
		0x22, 0x00, 0x07,	/* 页地址 0..7   */
	};
	int ret;

	ret = ssd_cmd(ssd, window, sizeof(window));
	if (ret)
		return ret;
	return ssd_send(ssd, SSD_CTRL_DATA, ssd->fb, sizeof(ssd->fb));
}

/* 上电初始化序列：缺 0x8D,0x14（电荷泵）就会全黑 */
static const u8 ssd_init_seq[] = {
	0xAE,			/* 关显示 */
	0xD5, 0x80,		/* 时钟分频 */
	0xA8, 0x3F,		/* 复用比 1/64 */
	0xD3, 0x00,		/* 显示偏移 0 */
	0x40,			/* 起始行 0 */
	0x8D, 0x14,		/* ★ 电荷泵开 */
	0x20, 0x00,		/* 内存寻址模式：水平 */
	0xA1,			/* 段重映射 */
	0xC8,			/* COM 扫描方向 */
	0xDA, 0x12,		/* COM 引脚配置 */
	0x81, 0xCF,		/* 对比度 */
	0xD9, 0xF1,		/* 预充电周期 */
	0xDB, 0x40,		/* VCOMH */
	0xA4,			/* 显示跟随 RAM */
	0xA6,			/* 正常显示（非反色） */
	0xAF,			/* 开显示 */
};

static ssize_t labssd_write(struct file *f, const char __user *ubuf,
			    size_t len, loff_t *ppos)
{
	struct labssd *ssd = container_of(f->private_data, struct labssd, mdev);
	loff_t off = *ppos;
	size_t n;
	int ret;

	if (off < 0 || off >= (loff_t)sizeof(ssd->fb))
		return -EINVAL;
	n = min_t(size_t, len, sizeof(ssd->fb) - (size_t)off);

	mutex_lock(&ssd->lock);
	if (copy_from_user(ssd->fb + off, ubuf, n)) {
		mutex_unlock(&ssd->lock);
		return -EFAULT;
	}
	mutex_unlock(&ssd->lock);

	*ppos = off + n;
	ret = ssd_flush(ssd);		/* 每次写都整屏刷新，够直观 */
	return ret ? ret : (ssize_t)n;
}

static const struct file_operations labssd_fops = {
	.owner  = THIS_MODULE,
	.write  = labssd_write,
	.llseek = no_llseek,
};

static int labssd_probe(struct i2c_client *client, const struct i2c_device_id *id)
{
	struct labssd *ssd;
	int ret, i;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -ENODEV;

	ssd = devm_kzalloc(&client->dev, sizeof(*ssd), GFP_KERNEL);
	if (!ssd)
		return -ENOMEM;

	ssd->client = client;
	mutex_init(&ssd->lock);

	#define SSD_INIT_TRIES  10
	#define SSD_INIT_DELAY  200

	for (i = 0; i < SSD_INIT_TRIES; i++) {
		ret = ssd_cmd(ssd, ssd_init_seq, sizeof(ssd_init_seq));
		if (!ret)
			break;
		if (ret != -ENXIO || i == SSD_INIT_TRIES - 1)
			break;
		dev_warn(&client->dev,
				"init NACK, retry %d/%d\n",
				i + 1, SSD_INIT_TRIES - 1);
		msleep(SSD_INIT_DELAY);
	}
	if (ret) {
		dev_err(&client->dev, "init sequence failed: %d\n", ret);
		return ret;
	}

	/* 点亮可见图案：黑白相间的横条纹，证明 probe 真写进去了 */
	for (i = 0; i < 8; i++)
		memset(ssd->fb + i * 128, (i & 1) ? 0x55 : 0xaa, 128);
	ret = ssd_flush(ssd);
	if (ret)
		return ret;

	ssd->mdev.minor = MISC_DYNAMIC_MINOR;
	ssd->mdev.name  = "labssd";
	ssd->mdev.fops  = &labssd_fops;
	ssd->mdev.mode  = 0666;
	ret = misc_register(&ssd->mdev);
	if (ret) {
		dev_err(&client->dev, "misc_register failed: %d\n", ret);
		return ret;
	}

	i2c_set_clientdata(client, ssd);
	dev_info(&client->dev, "probe ok: addr=0x%02x, /dev/labssd ready\n",
		 client->addr);
	return 0;
}

static int labssd_remove(struct i2c_client *client)
{
	struct labssd *ssd = i2c_get_clientdata(client);

	misc_deregister(&ssd->mdev);
	dev_info(&client->dev, "removed\n");
	return 0;
}

static const struct of_device_id labssd_of_match[] = {
	{ .compatible = "lubancat,labssd" },
	{ }
};
MODULE_DEVICE_TABLE(of, labssd_of_match);

/* 这张表让 /sys/bus/i2c/.../new_device 能按名字实例化，免重启调试用 */
static const struct i2c_device_id labssd_id[] = {
	{ "labssd", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, labssd_id);

static struct i2c_driver labssd_driver = {
	.driver = {
		.name		= "labssd",
		.of_match_table	= labssd_of_match,
	},
	.probe		= labssd_probe,
	.remove		= labssd_remove,	/* 4.19：返回 int */
	.id_table	= labssd_id,
};
module_i2c_driver(labssd_driver);

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("I2C SSD1306 demo: init sequence + framebuffer write");