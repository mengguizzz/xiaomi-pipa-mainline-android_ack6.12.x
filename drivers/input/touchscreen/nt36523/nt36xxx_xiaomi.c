// SPDX-License-Identifier: GPL-2.0-only
/* Pipa subset of Xiaomi's 4.19 touchfeature ABI for pen connection policy.
 * Unsupported touch modes deliberately return an error, not fake success.
 */
#include <linux/compat.h>
#include <linux/device.h>
#include <linux/input.h>
#include <linux/miscdevice.h>
#include <linux/uaccess.h>

#include "nt36xxx.h"

static DEFINE_MUTEX(pen_compat_lock);
static struct class *pen_touch_class;
static struct device *pen_touch_device;
static bool pen_compat_online;
static bool pen_active;
static bool pen_generation_two;
static bool pen_generation_one;
static int pen_mode_value;

static ssize_t pen_connect_strategy_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return sysfs_emit(buf, "%u\n", READ_ONCE(pen_active));
}
static DEVICE_ATTR_RO(pen_connect_strategy);

static long nvt_pen_ioctl(struct file *file, unsigned int cmd, unsigned long arg)
{
	int values[256];
	void __user *argp = (void __user *)arg;
	int operation = _IOC_NR(cmd), ret = 0, value;
	bool connected;
	char *envp[] = { "SOURCE=sysfs", NULL };

	if (copy_from_user(values, argp, sizeof(values)))
		return -EFAULT;
	if (values[0] != 20)
		return -EOPNOTSUPP;
	mutex_lock(&pen_compat_lock);
	if (!pen_compat_online || !ts) {
		ret = -ENODEV;
		goto out;
	}
	switch (operation) {
	case 0: /* SET_CUR_VALUE: stock generation in low nibble, state above. */
		value = values[1];
		if (value < -1 || value > 255) {
			ret = -EINVAL;
			break;
		}
		if ((value & 0xf) == 2)
			pen_generation_two = value >= 0 && (value >> 4);
		else if ((value & 0xf) == 1)
			pen_generation_one = value >= 0 && (value >> 4);
		connected = pen_generation_two && !pen_generation_one;
		mutex_lock(&ts->lock);
		ts->pen_input_dev_enable = connected;
		ret = disable_pen_input_device(false);
		if (ts->pen_input_dev) {
			input_report_key(ts->pen_input_dev, BTN_TOUCH, 0);
			input_report_key(ts->pen_input_dev, BTN_TOOL_PEN, 0);
			input_report_abs(ts->pen_input_dev, ABS_PRESSURE, 0);
			input_sync(ts->pen_input_dev);
		}
		mutex_unlock(&ts->lock);
		if (ret < 0)
			break;
		pen_mode_value = value;
		WRITE_ONCE(pen_active, connected && !ts->pen_is_charge);
		kobject_uevent_env(&pen_touch_device->kobj, KOBJ_CHANGE, envp);
		sysfs_notify(&pen_touch_device->kobj, NULL, "pen_connect_strategy");
		dev_info(&ts->client->dev, "pipa-pen: mode=%02x active=%u\n",
			 value, pen_active);
		values[0] = 0;
		break;
	case 1: /* GET_CUR_VALUE */
		values[0] = pen_mode_value;
		break;
	case 2: /* GET_DEF_VALUE */
		values[0] = 0;
		break;
	case 3: /* GET_MIN_VALUE */
		values[0] = -1;
		break;
	case 4: /* GET_MAX_VALUE */
		values[0] = 255;
		break;
	default:
		ret = -EOPNOTSUPP;
		break;
	}
	if (!ret && copy_to_user(argp, values, sizeof(values)))
		ret = -EFAULT;
out:
	mutex_unlock(&pen_compat_lock);
	return ret;
}

static const struct file_operations nvt_pen_fops = {
	.owner = THIS_MODULE,
	.open = nonseekable_open,
	.unlocked_ioctl = nvt_pen_ioctl,
	.compat_ioctl = compat_ptr_ioctl,
};

static struct miscdevice nvt_pen_misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = "xiaomi-touch",
	.fops = &nvt_pen_fops,
	.mode = 0660,
};

int nvt_xiaomi_pen_init(void)
{
	int ret;

	pen_touch_class = class_create("touch");
	if (IS_ERR(pen_touch_class))
		return PTR_ERR(pen_touch_class);
	pen_touch_device = device_create(pen_touch_class, NULL, 0, NULL, "touch_dev");
	if (IS_ERR(pen_touch_device)) {
		ret = PTR_ERR(pen_touch_device);
		goto destroy_class;
	}
	ret = device_create_file(pen_touch_device, &dev_attr_pen_connect_strategy);
	if (ret)
		goto destroy_device;
	ret = misc_register(&nvt_pen_misc);
	if (ret)
		goto remove_file;
	mutex_lock(&pen_compat_lock);
	pen_compat_online = true;
	mutex_unlock(&pen_compat_lock);
	return 0;

remove_file:
	device_remove_file(pen_touch_device, &dev_attr_pen_connect_strategy);
destroy_device:
	device_destroy(pen_touch_class, 0);
destroy_class:
	class_destroy(pen_touch_class);
	return ret;
}

void nvt_xiaomi_pen_exit(void)
{
	mutex_lock(&pen_compat_lock);
	if (!pen_compat_online) {
		mutex_unlock(&pen_compat_lock);
		return;
	}
	pen_compat_online = false;
	mutex_unlock(&pen_compat_lock);
	misc_deregister(&nvt_pen_misc);
	device_remove_file(pen_touch_device, &dev_attr_pen_connect_strategy);
	device_destroy(pen_touch_class, 0);
	class_destroy(pen_touch_class);
}
