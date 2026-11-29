// SPDX-License-Identifier: GPL-2.0-only
/*
 * Read-only view of the PM8150B fuel gauge left running by pipa firmware.
 * Register layout and scaling follow Qualcomm's downstream fg-reg.h and
 * fg-util.c (Copyright 2016-2021, The Linux Foundation).
 * This driver does not program the gauge, charger, profiles or SRAM.
 */
#include <linux/bitops.h>
#include <linux/iio/consumer.h>
#include <linux/math64.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/power_supply.h>
#include <linux/regmap.h>
#include <linux/workqueue.h>
#include <linux/unaligned.h>

struct pipa_fg {
	struct regmap *regmap;
	struct power_supply *psy;
	struct power_supply *usb;
	struct iio_channel *batt_therm;
	struct iio_channel *slave_therm;
	struct delayed_work work;
	u32 base;
};

/* SMB5 read-only status, from E404 smb5-reg.h / smb5-lib.c. */
static int pipa_usb_get_property(struct power_supply *psy,
			       enum power_supply_property prop,
			       union power_supply_propval *val)
{
	struct pipa_fg *fg = power_supply_get_drvdata(psy);
	unsigned int value;
	int ret;

	switch (prop) {
	case POWER_SUPPLY_PROP_PRESENT:
		ret = regmap_read(fg->regmap, 0x1310, &value);
		if (!ret)
			val->intval = !!(value & BIT(4));
		return ret;
	case POWER_SUPPLY_PROP_ONLINE:
		ret = regmap_read(fg->regmap, 0x110b, &value);
		if (!ret)
			val->intval = (value & BIT(4)) && (value & BIT(0));
		return ret;
	case POWER_SUPPLY_PROP_USB_TYPE:
		val->intval = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		ret = regmap_read(fg->regmap, 0x1310, &value);
		if (ret || !(value & BIT(4)))
			return ret;
		ret = regmap_read(fg->regmap, 0x1307, &value);
		if (ret || !(value & BIT(0)))
			return ret;
		ret = regmap_read(fg->regmap, 0x1308, &value);
		if (ret)
			return ret;
		if (value & BIT(3))
			val->intval = POWER_SUPPLY_USB_TYPE_DCP;
		else if (value & BIT(2))
			val->intval = POWER_SUPPLY_USB_TYPE_CDP;
		else if (value & BIT(0))
			val->intval = POWER_SUPPLY_USB_TYPE_SDP;
		return 0;
	default:
		return -EINVAL;
	}
}

static enum power_supply_property pipa_usb_properties[] = {
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_USB_TYPE,
};

static const struct power_supply_desc pipa_usb_desc = {
	.name = "usb",
	.type = POWER_SUPPLY_TYPE_USB,
	.usb_types = BIT(POWER_SUPPLY_USB_TYPE_UNKNOWN) |
		     BIT(POWER_SUPPLY_USB_TYPE_SDP) |
		     BIT(POWER_SUPPLY_USB_TYPE_CDP) |
		     BIT(POWER_SUPPLY_USB_TYPE_DCP),
	.properties = pipa_usb_properties,
	.num_properties = ARRAY_SIZE(pipa_usb_properties),
	.get_property = pipa_usb_get_property,
};

/* Read live/shadow pairs; never publish a torn sample as battery data. */
static int pipa_fg_sample(struct pipa_fg *fg, u32 reg, u32 copy,
			 unsigned int len, u8 *value)
{
	u8 shadow[2];
	int ret, i;

	for (i = 0; i < 5; i++) {
		ret = regmap_bulk_read(fg->regmap, fg->base + reg, value, len);
		if (ret)
			return ret;
		ret = regmap_bulk_read(fg->regmap, fg->base + copy, shadow, len);
		if (ret)
			return ret;
		if (!memcmp(value, shadow, len))
			return 0;
	}
	return -EAGAIN;
}

static int pipa_fg_get_property(struct power_supply *psy,
			       enum power_supply_property prop,
			       union power_supply_propval *val)
{
	struct pipa_fg *fg = power_supply_get_drvdata(psy);
	unsigned int status;
	u8 sample[2];
	int ret;

	switch (prop) {
	case POWER_SUPPLY_PROP_TEMP: {
		int main_temp, slave_temp;

		ret = iio_read_channel_processed(fg->batt_therm, &main_temp);
		if (ret < 0)
			return ret;
		ret = iio_read_channel_processed(fg->slave_therm, &slave_temp);
		if (ret < 0)
			return ret;
		/* Downstream pipa reports the hotter of the two battery sensors. */
		val->intval = max(main_temp, slave_temp) / 100;
		return 0;
	}
	case POWER_SUPPLY_PROP_PRESENT:
		ret = regmap_read(fg->regmap, fg->base + 0x107, &status);
		if (ret)
			return ret;
		val->intval = !(status & BIT(2));
		return 0;
	case POWER_SUPPLY_PROP_STATUS:
		ret = regmap_read(fg->regmap, 0x110b, &status);
		if (ret)
			return ret;
		if (!(status & BIT(4)) || !(status & BIT(0))) {
			val->intval = POWER_SUPPLY_STATUS_DISCHARGING;
			return 0;
		}
		ret = regmap_read(fg->regmap, 0x1006, &status);
		if (ret)
			return ret;
		switch (status & GENMASK(2, 0)) {
		case 1: /* trickle */
		case 2: /* pre-charge */
		case 3: /* full-on */
		case 4: /* taper */
			val->intval = POWER_SUPPLY_STATUS_CHARGING;
			break;
		case 5: /* terminated */
			val->intval = POWER_SUPPLY_STATUS_FULL;
			break;
		default: /* inhibit / pause / disable */
			val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
		}
		return 0;
	case POWER_SUPPLY_PROP_CAPACITY:
		ret = pipa_fg_sample(fg, 0x09, 0x0a, 1, sample);
		if (ret)
			return ret;
		val->intval = DIV_ROUND_CLOSEST(sample[0] * 100, 255);
		return 0;
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
		ret = pipa_fg_sample(fg, 0x1a0, 0x1a6, 2, sample);
		if (ret)
			return ret;
		val->intval = div_u64((u64)get_unaligned_le16(sample) * 122070, 1000);
		return 0;
	case POWER_SUPPLY_PROP_CURRENT_NOW:
		ret = pipa_fg_sample(fg, 0x1a2, 0x1a8, 2, sample);
		if (ret)
			return ret;
		/* Downstream gauge convention: negative while charging. */
		val->intval = div_s64((s64)(s16)get_unaligned_le16(sample) * 488281, 1000);
		return 0;
	default:
		return -EINVAL;
	}
}

static enum power_supply_property pipa_fg_properties[] = {
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_TEMP,
};

static const struct power_supply_desc pipa_fg_desc = {
	.name = "battery",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = pipa_fg_properties,
	.num_properties = ARRAY_SIZE(pipa_fg_properties),
	.get_property = pipa_fg_get_property,
};

static void pipa_fg_poll(struct work_struct *work)
{
	struct pipa_fg *fg = container_of(to_delayed_work(work), struct pipa_fg, work);

	power_supply_changed(fg->psy);
	power_supply_changed(fg->usb);
	schedule_delayed_work(&fg->work, msecs_to_jiffies(5000));
}

static void pipa_fg_stop(void *data)
{
	struct pipa_fg *fg = data;

	cancel_delayed_work_sync(&fg->work);
}

static int pipa_fg_probe(struct platform_device *pdev)
{
	struct power_supply_config config = {};
	struct pipa_fg *fg;
	unsigned int type, subtype;
	int ret;

	if (!of_machine_is_compatible("xiaomi,pipa"))
		return -ENODEV;
	fg = devm_kzalloc(&pdev->dev, sizeof(*fg), GFP_KERNEL);
	if (!fg)
		return -ENOMEM;
	fg->regmap = dev_get_regmap(pdev->dev.parent, NULL);
	if (!fg->regmap)
		return -EPROBE_DEFER;
	ret = of_property_read_u32(pdev->dev.of_node, "reg", &fg->base);
	if (ret)
		return ret;
	ret = regmap_read(fg->regmap, fg->base + 4, &type);
	if (ret)
		return ret;
	ret = regmap_read(fg->regmap, fg->base + 5, &subtype);
	if (ret)
		return ret;
	if (type != 0x0d || subtype != 0x10)
		return dev_err_probe(&pdev->dev, -ENODEV, "Unexpected FG peripheral %x/%x\n",
				     type, subtype);
	config.drv_data = fg;
	ret = regmap_read(fg->regmap, 0x1004, &type);
	if (ret)
		return ret;
	ret = regmap_read(fg->regmap, 0x1005, &subtype);
	if (ret)
		return ret;
	if (type != 0x02 || subtype != 0x80)
		return dev_err_probe(&pdev->dev, -ENODEV,
				    "Unexpected charger peripheral %x/%x\n", type, subtype);
	fg->batt_therm = devm_iio_channel_get(&pdev->dev, "batt-therm");
	if (IS_ERR(fg->batt_therm))
		return dev_err_probe(&pdev->dev, PTR_ERR(fg->batt_therm),
				     "Battery thermistor unavailable\n");
	fg->slave_therm = devm_iio_channel_get(&pdev->dev, "batt-slave-therm");
	if (IS_ERR(fg->slave_therm))
		return dev_err_probe(&pdev->dev, PTR_ERR(fg->slave_therm),
				     "Slave battery thermistor unavailable\n");
	config.of_node = pdev->dev.of_node;
	fg->psy = devm_power_supply_register(&pdev->dev, &pipa_fg_desc, &config);
	if (IS_ERR(fg->psy))
		return PTR_ERR(fg->psy);
	fg->usb = devm_power_supply_register(&pdev->dev, &pipa_usb_desc, &config);
	if (IS_ERR(fg->usb))
		return PTR_ERR(fg->usb);
	INIT_DEFERRABLE_WORK(&fg->work, pipa_fg_poll);
	ret = devm_add_action_or_reset(&pdev->dev, pipa_fg_stop, fg);
	if (ret)
		return ret;
	schedule_delayed_work(&fg->work, msecs_to_jiffies(5000));
	dev_info(&pdev->dev, "Read-only firmware fuel gauge registered\n");
	return 0;
}

static const struct of_device_id pipa_fg_match[] = {
	{ .compatible = "xiaomi,pipa-pm8150b-fg-monitor" },
	{}
};
MODULE_DEVICE_TABLE(of, pipa_fg_match);

static struct platform_driver pipa_fg_driver = {
	.probe = pipa_fg_probe,
	.driver = {
		.name = "pipa-fg-monitor",
		.of_match_table = pipa_fg_match,
	},
};
module_platform_driver(pipa_fg_driver);

MODULE_DESCRIPTION("Pipa PM8150B read-only firmware fuel gauge monitor");
MODULE_LICENSE("GPL");
