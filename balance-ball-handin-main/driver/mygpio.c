// FIL: mygpio.c - GPIO character driver til Balance Ball
// Opretter to device-noder:
//   /dev/mygpio-btn (minor 0): read() returnerer knappens værdi ("0" eller "1")
//   /dev/mygpio-led (minor 1): write() med "0" eller "1" slukker/tænder LED'en
// Bemærk: Kernekode er ren C - ingen C++ eller C++-biblioteker.

#include <linux/module.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/cdev.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/gpio/consumer.h>
#include <linux/of_gpio.h>

#define DRIVER_NAME "mygpio"   // Skal starte med "my" (udev-regel)
#define BTN_NAME    "btn"      // Minor 0 -> /dev/mygpio-btn
#define LED_NAME    "led"      // Minor 1 -> /dev/mygpio-led

#define BTN_MINOR 0
#define LED_MINOR 1

static dev_t dev_num;
static struct cdev mygpio_cdev;
static struct class *mygpio_class;
static struct gpio_desc *gpio_btn;   // Knap (input)
static struct gpio_desc *gpio_led;   // LED (output)

static ssize_t mygpio_read(struct file *file, char __user *buf, size_t len, loff_t *off)
{
    char kbuf[16]; // Buffer i kernen
    int value;
    int n;

    // Find ud af hvilken node der er læst fra ud fra minor-nummeret
    int minor = iminor(file->f_inode);

    switch (minor) {
    case BTN_MINOR:
        if (!gpio_btn)
            return -ENODEV;
        value = gpiod_get_value(gpio_btn);   // Læs knappens tilstand (aktiv lav: 0 = trykket)
        break;
    case LED_MINOR:
        if (!gpio_led)
            return -ENODEV;
        value = gpiod_get_value(gpio_led);   // Læs LED'ens nuværende tilstand
        break;
    default:
        return -ENODEV;
    }

    // Formatér værdien som tekst
    n = snprintf(kbuf, sizeof(kbuf), "%d\n", value);
    if (len < n)
        return -EINVAL;

    // Kopiér teksten til user space
    if (copy_to_user(buf, kbuf, n))
        return -EFAULT;

    return n; // Returnér længden af teksten
}

static ssize_t mygpio_write(struct file *file, const char __user *buf, size_t len, loff_t *off)
{
    char kbuf[16];
    int value;
    int minor = iminor(file->f_inode);

    // Kun LED-noden kan skrives til
    if (minor != LED_MINOR || !gpio_led)
        return -EPERM;

    // Tjek at LED'en faktisk er en output (0 = output)
    if (gpiod_get_direction(gpio_led) != 0)
        return -EPERM;

    // Fejl hvis data er større end bufferen i kernen
    if (len >= sizeof(kbuf))
        return -EINVAL;

    // Kopiér data fra user space til kernen
    if (copy_from_user(kbuf, buf, len))
        return -EFAULT;

    // Nulterminér, så bufferen er en C-streng
    kbuf[len] = '\0';

    // Konvertér tekst til tal ("0" eller "1", evt. med linjeskift)
    if (kstrtoint(kbuf, 0, &value))
        return -EINVAL;

    // Sæt LED'en
    gpiod_set_value(gpio_led, value ? 1 : 0);

    return len; // Hele beskeden er skrevet
}

// Filoperationer - open/close bruger kernens standardimplementering
static struct file_operations mygpio_fops = {
    .owner = THIS_MODULE,
    .read  = mygpio_read,
    .write = mygpio_write,
};

static int mygpio_probe(struct platform_device *pdev)
{
    struct device *dev = &pdev->dev;

    // Reservér knappen: "my" fra "my-gpios" i device tree, indeks 0, som input
    gpio_btn = gpiod_get_index(dev, "my", 0, GPIOD_IN);
    if (IS_ERR(gpio_btn)) {
        dev_err(dev, "kunne ikke reservere knap-GPIO\n");
        int err = PTR_ERR(gpio_btn);
        gpio_btn = NULL;
        return err;
    }

    // Reservér LED'en: indeks 1, som output der starter slukket
    gpio_led = gpiod_get_index(dev, "my", 1, GPIOD_OUT_LOW);
    if (IS_ERR(gpio_led)) {
        dev_err(dev, "kunne ikke reservere LED-GPIO\n");
        int err = PTR_ERR(gpio_led);
        gpio_led = NULL;
        gpiod_put(gpio_btn);
        gpio_btn = NULL;
        return err;
    }

    dev_info(dev, "knap og LED reserveret\n");
    return 0;
}

static void mygpio_remove(struct platform_device *pdev)
{
    // Frigiv det der blev reserveret i probe (omvendt rækkefølge)
    if (gpio_led) {
        gpiod_set_value(gpio_led, 0);   // Sluk LED'en
        gpiod_put(gpio_led);
        gpio_led = NULL;
    }
    if (gpio_btn) {
        gpiod_put(gpio_btn);
        gpio_btn = NULL;
    }
}

// Driveren matcher enheder i device tree med samme "compatible"
static const struct of_device_id of_mygpio_platform_device_match[] = {
    { .compatible = "au-ece, my-gpio", }, {},
};
MODULE_DEVICE_TABLE(of, of_mygpio_platform_device_match);

static struct platform_driver mygpio_platform_driver = {
    .probe  = mygpio_probe,
    .remove = mygpio_remove,
    .driver = {
        .name           = "mygpio",
        .of_match_table = of_mygpio_platform_device_match,
        .owner          = THIS_MODULE,
    },
};

static int mygpio_init(void)
{
    int ret;

    // Bed om et ledigt major-nummer og minor-numre [0..255]
    ret = alloc_chrdev_region(&dev_num, 0, 255, DRIVER_NAME);
    if (ret)
        return ret;

    // Initialisér character driveren med filoperationerne og tilføj den til kernen
    cdev_init(&mygpio_cdev, &mygpio_fops);
    ret = cdev_add(&mygpio_cdev, dev_num, 255);
    if (ret)
        goto unregister_region;

    // Opret en klasse i /sys/class (nødvendig for device-noder)
    mygpio_class = class_create(DRIVER_NAME);
    if (IS_ERR(mygpio_class)) {
        ret = PTR_ERR(mygpio_class);
        goto del_cdev;
    }

    // Opret én node pr. enhed: minor 0 = knap, minor 1 = LED
    device_create(mygpio_class, NULL, MKDEV(MAJOR(dev_num), BTN_MINOR), NULL, "%s-%s", DRIVER_NAME, BTN_NAME);
    device_create(mygpio_class, NULL, MKDEV(MAJOR(dev_num), LED_MINOR), NULL, "%s-%s", DRIVER_NAME, LED_NAME);

    // Registrér som platform driver (enheder beskrevet i device tree)
    ret = platform_driver_register(&mygpio_platform_driver);
    if (ret)
        goto cleanup_device;

    printk(KERN_INFO "%s: indlæst (major=%d)\n", DRIVER_NAME, MAJOR(dev_num));
    return 0;

cleanup_device:
    device_destroy(mygpio_class, MKDEV(MAJOR(dev_num), LED_MINOR));
    device_destroy(mygpio_class, MKDEV(MAJOR(dev_num), BTN_MINOR));
    class_destroy(mygpio_class);
del_cdev:
    cdev_del(&mygpio_cdev);
unregister_region:
    unregister_chrdev_region(dev_num, 255);
    return ret;
}

static void mygpio_exit(void)
{
    // Oprydning sker i omvendt rækkefølge af init
    platform_driver_unregister(&mygpio_platform_driver);
    device_destroy(mygpio_class, MKDEV(MAJOR(dev_num), LED_MINOR));
    device_destroy(mygpio_class, MKDEV(MAJOR(dev_num), BTN_MINOR));
    class_destroy(mygpio_class);
    cdev_del(&mygpio_cdev);
    unregister_chrdev_region(dev_num, 255);
    printk(KERN_INFO "%s: fjernet\n", DRIVER_NAME);
}

module_init(mygpio_init);
module_exit(mygpio_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Rasmus Mousten Christensen");
MODULE_DESCRIPTION("GPIO character driver (knap og LED) til Balance Ball");
