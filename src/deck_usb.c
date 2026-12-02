/*
 * T-006: ESP32-S3 USB host glue for the Elgato Stream Deck MK.2.
 *
 * All Stream Deck protocol details (reports, packets, key parsing) live in
 * deck_core; this file only moves bytes over USB.
 *
 * Threading: usb_host_client_handle_events() runs every callback in the client
 * task. The blocking send functions below take a mutex and wait on a
 * semaphore that a callback gives, so they must never be called from a
 * callback or from the client task itself.
 */
#include "deck_usb.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "usb/usb_host.h"

#include "streamdeck.h"

/* Control request fields for HID SET_REPORT (USB HID 1.11, 7.2.2). */
#define HID_REPORT_TYPE_OUTPUT   0x02
#define HID_REPORT_TYPE_FEATURE  0x03
#define HID_REQ_SET_REPORT       0x09
#define HID_BM_REQUEST_TYPE      0x21   /* host-to-device, class, interface */

/* HID class code, from the USB device class list. */
#define USB_HID_CLASS            0x03

#define KEY_REPORT_SIZE          512    /* the deck's input report size */
#define KEY_REPORT_BUFFER_SIZE   1024   /* enough for any full-speed MPS rounding */
#define FS_INTR_MAX_MPS          64     /* USB 2.0 full-speed interrupt endpoint limit */

#define SEND_TIMEOUT_MS          1000
#define KEY_QUEUE_LENGTH         8

#define HOST_LIB_TASK_STACK      4096
#define HOST_LIB_TASK_PRIORITY   5
#define CLIENT_TASK_STACK        4096
#define CLIENT_TASK_PRIORITY     6
#define CLIENT_MAX_EVENT_MSG     5

#define CONNECTED_BIT            BIT0

static const char *TAG = "deck_usb";

typedef struct {
    bool pressed[SD_KEY_COUNT];
} key_state_t;

/* Per-transfer completion state; the generation rejects completions from a previous connection. */
typedef struct {
    volatile uint32_t generation;
    volatile bool in_flight;
} send_context_t;

typedef struct {
    uint8_t number;
    uint8_t alternate;
    uint8_t in_addr;
    int in_mps;
    uint8_t out_addr;
    int out_mps;
    bool has_out;
} hid_interface_t;

static bool s_started;
static bool s_client_registered;
static usb_host_client_handle_t s_client;

static SemaphoreHandle_t s_send_lock;       /* serializes device changes and sends */
static SemaphoreHandle_t s_send_done;
static QueueHandle_t s_key_queue;
static EventGroupHandle_t s_events;

/* Current deck, published under s_send_lock. */
static usb_device_handle_t s_dev_hdl;
static uint8_t s_intf_num;
static uint8_t s_ep_in_addr;
static uint8_t s_ep_out_addr;
static bool s_has_ep_out;
static volatile uint32_t s_generation;

/* Allocated once on the first deck and reused for every connection. */
static usb_transfer_t *s_in_xfer;
static usb_transfer_t *s_out_xfer;
static usb_transfer_t *s_ctrl_xfer;
static send_context_t s_out_ctx;
static send_context_t s_ctrl_ctx;

/* Key input stream state, owned by the client task. */
static volatile bool s_in_running;
static volatile uint32_t s_in_generation;
static volatile bool s_in_xfer_busy;

/* Events the client callback hands to the client task. */
static volatile bool s_new_dev_pending;
static volatile uint8_t s_new_dev_addr;
static volatile bool s_dev_gone_pending;
static volatile usb_device_handle_t s_gone_dev_hdl;

static const char *transfer_status_name(usb_transfer_status_t status)
{
    switch (status) {
    case USB_TRANSFER_STATUS_COMPLETED:
        return "completed";
    case USB_TRANSFER_STATUS_ERROR:
        return "error";
    case USB_TRANSFER_STATUS_TIMED_OUT:
        return "timed out";
    case USB_TRANSFER_STATUS_CANCELED:
        return "canceled";
    case USB_TRANSFER_STATUS_STALL:
        return "stalled";
    case USB_TRANSFER_STATUS_OVERFLOW:
        return "overflow";
    case USB_TRANSFER_STATUS_SKIPPED:
        return "skipped";
    case USB_TRANSFER_STATUS_NO_DEVICE:
        return "no device";
    default:
        return "unknown";
    }
}

static void send_transfer_cb(usb_transfer_t *transfer)
{
    send_context_t *ctx = (send_context_t *)transfer->context;

    if (ctx == NULL || ctx->generation != s_generation) {
        return;     /* completion from a connection that is already gone */
    }
    ctx->in_flight = false;
    (void)xSemaphoreGive(s_send_done);
}

static int submit_and_wait(usb_transfer_t *transfer, send_context_t *ctx,
                           bool control, const char *what)
{
    /* Drop any stale completion token before the transfer goes out. */
    while (xSemaphoreTake(s_send_done, 0) == pdTRUE) {
    }

    ctx->generation = s_generation;
    ctx->in_flight = true;

    esp_err_t err = control
                        ? usb_host_transfer_submit_control(s_client, transfer)
                        : usb_host_transfer_submit(transfer);
    if (err != ESP_OK) {
        ctx->in_flight = false;
        ESP_LOGE(TAG, "%s: submit failed: %s", what, esp_err_to_name(err));
        return -1;
    }

    if (xSemaphoreTake(s_send_done, pdMS_TO_TICKS(SEND_TIMEOUT_MS)) != pdTRUE) {
        ESP_LOGE(TAG, "%s: timed out after %d ms", what, SEND_TIMEOUT_MS);
        return -1;      /* leave in_flight set: the transfer is still owned by the host */
    }
    if (transfer->status != USB_TRANSFER_STATUS_COMPLETED) {
        ESP_LOGE(TAG, "%s: transfer failed (%s)", what,
                 transfer_status_name(transfer->status));
        return -1;
    }
    return 0;
}

static void queue_key_state(const bool pressed[SD_KEY_COUNT])
{
    key_state_t state;
    key_state_t dropped;

    memcpy(state.pressed, pressed, sizeof state.pressed);
    if (xQueueSend(s_key_queue, &state, 0) == pdTRUE) {
        return;
    }

    /* Full: drop the oldest state, like a slow consumer would want. */
    if (xQueueReceive(s_key_queue, &dropped, 0) == pdTRUE &&
        xQueueSend(s_key_queue, &state, 0) != pdTRUE) {
        ESP_LOGW(TAG, "dropping a key state: queue full");
    }
}

static void in_transfer_cb(usb_transfer_t *transfer)
{
    bool current;

    s_in_xfer_busy = false;
    current = s_in_running && s_in_generation == s_generation;

    if (transfer->status == USB_TRANSFER_STATUS_COMPLETED) {
        bool pressed[SD_KEY_COUNT];

        if (sd_parse_key_report(transfer->data_buffer,
                                (size_t)transfer->actual_num_bytes,
                                pressed) != 0) {
            ESP_LOGW(TAG, "ignoring unparsable key report (%d bytes)",
                     transfer->actual_num_bytes);
        } else if (current) {
            queue_key_state(pressed);
        }
    } else if (transfer->status == USB_TRANSFER_STATUS_CANCELED ||
               transfer->status == USB_TRANSFER_STATUS_NO_DEVICE) {
        current = false;        /* unplug: the client task tears the deck down */
    } else {
        ESP_LOGW(TAG, "key read failed (%s)",
                 transfer_status_name(transfer->status));
        if (transfer->status == USB_TRANSFER_STATUS_STALL) {
            current = false;    /* halted endpoint: stop until it is cleared */
        } else if (current) {
            /* Errors halt the pipe: flush + clear it so the next read works. */
            (void)usb_host_endpoint_flush(transfer->device_handle, transfer->bEndpointAddress);
            (void)usb_host_endpoint_clear(transfer->device_handle, transfer->bEndpointAddress);
        }
    }

    if (!current) {
        return;
    }
    s_in_xfer_busy = true;
    esp_err_t err = usb_host_transfer_submit(transfer);
    if (err != ESP_OK) {
        s_in_xfer_busy = false;
        ESP_LOGW(TAG, "resubmitting key read failed: %s", esp_err_to_name(err));
        s_in_running = false;
    }
}

static void client_event_cb(const usb_host_client_event_msg_t *event_msg,
                            void *arg)
{
    (void)arg;

    switch (event_msg->event) {
    case USB_HOST_CLIENT_EVENT_NEW_DEV:
        s_new_dev_addr = event_msg->new_dev.address;
        s_new_dev_pending = true;
        break;
    case USB_HOST_CLIENT_EVENT_DEV_GONE:
        s_gone_dev_hdl = event_msg->dev_gone.dev_hdl;
        s_dev_gone_pending = true;
        break;
    default:
        ESP_LOGD(TAG, "ignoring USB client event %d", event_msg->event);
        break;
    }
}

static int send_feature_locked(const uint8_t *report, size_t len)
{
    usb_setup_packet_t *setup;

    if (s_dev_hdl == NULL) {
        ESP_LOGE(TAG, "feature report: no Stream Deck connected");
        return -1;
    }
    if (s_ctrl_xfer == NULL || s_ctrl_ctx.in_flight) {
        ESP_LOGE(TAG, "feature report: control transfer busy");
        return -1;
    }
    if (sizeof(usb_setup_packet_t) + len > s_ctrl_xfer->data_buffer_size) {
        ESP_LOGE(TAG, "feature report: %u bytes is too long",
                 (unsigned)len);
        return -1;
    }

    setup = (usb_setup_packet_t *)s_ctrl_xfer->data_buffer;
    setup->bmRequestType = HID_BM_REQUEST_TYPE;
    setup->bRequest = HID_REQ_SET_REPORT;
    setup->wValue = (uint16_t)((HID_REPORT_TYPE_FEATURE << 8) | report[0]);
    setup->wIndex = s_intf_num;
    setup->wLength = (uint16_t)len;
    memcpy(s_ctrl_xfer->data_buffer + sizeof(usb_setup_packet_t), report, len);

    s_ctrl_xfer->device_handle = s_dev_hdl;
    s_ctrl_xfer->bEndpointAddress = 0;      /* control transfers use EP0 */
    s_ctrl_xfer->num_bytes = (int)(sizeof(usb_setup_packet_t) + len);
    s_ctrl_xfer->callback = send_transfer_cb;
    s_ctrl_xfer->context = &s_ctrl_ctx;

    return submit_and_wait(s_ctrl_xfer, &s_ctrl_ctx, true, "feature report");
}

static int write_image_locked(const uint8_t *data, size_t len)
{
    usb_setup_packet_t *setup;

    if (s_dev_hdl == NULL) {
        ESP_LOGE(TAG, "image packet: no Stream Deck connected");
        return -1;
    }

    if (s_has_ep_out) {
        if (s_out_xfer == NULL || s_out_ctx.in_flight) {
            ESP_LOGE(TAG, "image packet: interrupt OUT transfer busy");
            return -1;
        }
        if (len > s_out_xfer->data_buffer_size) {
            ESP_LOGE(TAG, "image packet: %u bytes is too long",
                     (unsigned)len);
            return -1;
        }

        memcpy(s_out_xfer->data_buffer, data, len);
        s_out_xfer->device_handle = s_dev_hdl;
        s_out_xfer->bEndpointAddress = s_ep_out_addr;
        s_out_xfer->num_bytes = (int)len;
        s_out_xfer->callback = send_transfer_cb;
        s_out_xfer->context = &s_out_ctx;

        return submit_and_wait(s_out_xfer, &s_out_ctx, false, "image packet");
    }

    /* No interrupt OUT endpoint: send the report through EP0 instead. */
    if (s_ctrl_xfer == NULL || s_ctrl_ctx.in_flight) {
        ESP_LOGE(TAG, "image packet: control transfer busy");
        return -1;
    }
    if (sizeof(usb_setup_packet_t) + len > s_ctrl_xfer->data_buffer_size) {
        ESP_LOGE(TAG, "image packet: %u bytes is too long", (unsigned)len);
        return -1;
    }

    setup = (usb_setup_packet_t *)s_ctrl_xfer->data_buffer;
    setup->bmRequestType = HID_BM_REQUEST_TYPE;
    setup->bRequest = HID_REQ_SET_REPORT;
    setup->wValue = (uint16_t)((HID_REPORT_TYPE_OUTPUT << 8) | data[0]);
    setup->wIndex = s_intf_num;
    setup->wLength = (uint16_t)len;
    memcpy(s_ctrl_xfer->data_buffer + sizeof(usb_setup_packet_t), data, len);

    s_ctrl_xfer->device_handle = s_dev_hdl;
    s_ctrl_xfer->bEndpointAddress = 0;
    s_ctrl_xfer->num_bytes = (int)(sizeof(usb_setup_packet_t) + len);
    s_ctrl_xfer->callback = send_transfer_cb;
    s_ctrl_xfer->context = &s_ctrl_ctx;

    return submit_and_wait(s_ctrl_xfer, &s_ctrl_ctx, true, "image packet");
}

static bool find_hid_interface(const usb_config_desc_t *config,
                               hid_interface_t *out)
{
    int offset = 0;
    const usb_standard_desc_t *desc = (const usb_standard_desc_t *)config;

    while ((desc = usb_parse_next_descriptor(desc, config->wTotalLength,
                                             &offset)) != NULL) {
        const usb_intf_desc_t *intf;
        hid_interface_t found = {0};
        int intf_offset;

        if (desc->bDescriptorType != USB_B_DESCRIPTOR_TYPE_INTERFACE) {
            continue;
        }
        intf = (const usb_intf_desc_t *)desc;
        if (intf->bInterfaceClass != USB_HID_CLASS) {
            continue;
        }

        found.number = intf->bInterfaceNumber;
        found.alternate = intf->bAlternateSetting;
        intf_offset = offset;

        for (int i = 0; i < intf->bNumEndpoints; i++) {
            int ep_offset = intf_offset;
            const usb_ep_desc_t *ep = usb_parse_endpoint_descriptor_by_index(
                intf, i, config->wTotalLength, &ep_offset);
            int mps;

            if (ep == NULL ||
                (ep->bmAttributes & USB_BM_ATTRIBUTES_XFERTYPE_MASK) !=
                    USB_BM_ATTRIBUTES_XFER_INT) {
                continue;
            }
            mps = ep->wMaxPacketSize & USB_W_MAX_PACKET_SIZE_MPS_MASK;
            if (mps > FS_INTR_MAX_MPS &&
                !(ep->bEndpointAddress & USB_B_ENDPOINT_ADDRESS_EP_DIR_MASK)) {
                /* The deck reports high-speed sizes even at full speed. Its IN
                 * endpoint really sends 512-byte packets (sdkconfig biases the
                 * FIFO to IN for that), but it accepts 64-byte OUT packets, and
                 * a 1024-byte OUT MPS cannot fit the S3's ~800-byte FIFO. Clamp
                 * the OUT MPS in the host's cached copy (heap RAM). */
                ESP_LOGW(TAG, "EP 0x%02x MPS %d -> %d (full speed)",
                         ep->bEndpointAddress, mps, FS_INTR_MAX_MPS);
                ((usb_ep_desc_t *)ep)->wMaxPacketSize = FS_INTR_MAX_MPS;
                mps = FS_INTR_MAX_MPS;
            }
            if (ep->bEndpointAddress & USB_B_ENDPOINT_ADDRESS_EP_DIR_MASK) {
                found.in_addr = ep->bEndpointAddress;
                found.in_mps = mps;
            } else {
                found.out_addr = ep->bEndpointAddress;
                found.out_mps = mps;
                found.has_out = true;
            }
        }

        if (found.in_addr != 0) {
            *out = found;
            return true;
        }
    }
    return false;
}

static void release_and_close(usb_device_handle_t dev, uint8_t intf_num,
                              bool claimed)
{
    esp_err_t err;

    if (claimed) {
        err = usb_host_interface_release(s_client, dev, intf_num);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "releasing HID interface %u failed: %s", intf_num,
                     esp_err_to_name(err));
        }
    }
    err = usb_host_device_close(s_client, dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "closing the USB device failed: %s",
                 esp_err_to_name(err));
    }
}

/*
 * Stop and drain one endpoint before releasing the interface. Release refuses
 * to run while the endpoint still has transfers in flight.
 */
static void reset_endpoint(usb_device_handle_t dev, uint8_t ep_addr)
{
    esp_err_t err = usb_host_endpoint_halt(dev, ep_addr);

    if (err != ESP_OK) {
        ESP_LOGW(TAG, "halting endpoint 0x%02x failed: %s", ep_addr,
                 esp_err_to_name(err));
    }
    err = usb_host_endpoint_flush(dev, ep_addr);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "flushing endpoint 0x%02x failed: %s", ep_addr,
                 esp_err_to_name(err));
    }
    err = usb_host_endpoint_clear(dev, ep_addr);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "clearing endpoint 0x%02x failed: %s", ep_addr,
                 esp_err_to_name(err));
    }
}

/*
 * Flushed transfers complete through callbacks that only run inside
 * usb_host_client_handle_events() (this task), so pump events until the key
 * read callback has run.
 */
static void wait_for_key_read_to_finish(void)
{
    for (int i = 0; i < 10 && s_in_xfer_busy; i++) {
        (void)usb_host_client_handle_events(s_client, 0);
        vTaskDelay(1);
    }
    if (s_in_xfer_busy) {
        ESP_LOGW(TAG, "key read transfer did not finish while disconnecting");
    }
}

static esp_err_t alloc_transfers(usb_device_handle_t dev,
                                 const hid_interface_t *hid)
{
    esp_err_t err;
    int in_num_bytes;

    if (s_in_xfer == NULL) {
        err = usb_host_transfer_alloc(KEY_REPORT_BUFFER_SIZE, 0, &s_in_xfer);
        if (err != ESP_OK) {
            s_in_xfer = NULL;
            return err;
        }
    }
    if (s_out_xfer == NULL) {
        err = usb_host_transfer_alloc(SD_IMAGE_REPORT_SIZE, 0, &s_out_xfer);
        if (err != ESP_OK) {
            s_out_xfer = NULL;
            return err;
        }
    }
    if (s_ctrl_xfer == NULL) {
        err = usb_host_transfer_alloc(sizeof(usb_setup_packet_t) +
                                          SD_IMAGE_REPORT_SIZE,
                                      0, &s_ctrl_xfer);
        if (err != ESP_OK) {
            s_ctrl_xfer = NULL;
            return err;
        }
    }

    in_num_bytes = usb_round_up_to_mps(KEY_REPORT_SIZE, hid->in_mps);
    if (in_num_bytes <= 0 ||
        (size_t)in_num_bytes > s_in_xfer->data_buffer_size) {
        ESP_LOGE(TAG, "key report of %d bytes does not fit the buffer (MPS %d)",
                 in_num_bytes, hid->in_mps);
        return ESP_ERR_INVALID_SIZE;
    }

    s_in_xfer->device_handle = dev;
    s_in_xfer->bEndpointAddress = hid->in_addr;
    s_in_xfer->num_bytes = in_num_bytes;
    s_in_xfer->callback = in_transfer_cb;
    s_in_xfer->context = NULL;

    s_out_xfer->device_handle = dev;
    s_out_xfer->bEndpointAddress = hid->out_addr;
    s_out_xfer->num_bytes = SD_IMAGE_REPORT_SIZE;
    s_out_xfer->callback = send_transfer_cb;
    s_out_xfer->context = &s_out_ctx;

    s_ctrl_xfer->device_handle = dev;
    s_ctrl_xfer->bEndpointAddress = 0;
    s_ctrl_xfer->num_bytes = sizeof(usb_setup_packet_t) + SD_FEATURE_REPORT_SIZE;
    s_ctrl_xfer->callback = send_transfer_cb;
    s_ctrl_xfer->context = &s_ctrl_ctx;

    return ESP_OK;
}

static void teardown_deck(void)
{
    usb_device_handle_t dev;
    uint8_t intf_num;
    uint8_t ep_in_addr;
    uint8_t ep_out_addr;
    bool has_ep_out;

    xSemaphoreTake(s_send_lock, portMAX_DELAY);

    s_generation++;
    s_in_running = false;
    s_in_generation = 0;
    xEventGroupClearBits(s_events, CONNECTED_BIT);

    dev = s_dev_hdl;
    intf_num = s_intf_num;
    ep_in_addr = s_ep_in_addr;
    ep_out_addr = s_ep_out_addr;
    has_ep_out = s_has_ep_out;
    s_dev_hdl = NULL;
    s_intf_num = 0;
    s_ep_in_addr = 0;
    s_ep_out_addr = 0;
    s_has_ep_out = false;
    s_out_ctx.in_flight = false;
    s_ctrl_ctx.in_flight = false;

    if (dev != NULL) {
        if (ep_in_addr != 0) {
            reset_endpoint(dev, ep_in_addr);
        }
        if (has_ep_out && ep_out_addr != 0) {
            reset_endpoint(dev, ep_out_addr);
        }
        wait_for_key_read_to_finish();

        release_and_close(dev, intf_num, true);
    }

    xSemaphoreGive(s_send_lock);
    if (s_key_queue != NULL) {
        (void)xQueueReset(s_key_queue);
    }
}

static void open_deck(uint8_t dev_addr)
{
    usb_device_handle_t dev = NULL;
    const usb_device_desc_t *dev_desc = NULL;
    const usb_config_desc_t *config_desc = NULL;
    hid_interface_t hid;
    esp_err_t err;

    err = usb_host_device_open(s_client, dev_addr, &dev);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "opening USB device %u failed: %s", dev_addr,
                 esp_err_to_name(err));
        return;
    }

    err = usb_host_get_device_descriptor(dev, &dev_desc);
    if (err != ESP_OK || dev_desc == NULL) {
        ESP_LOGE(TAG, "reading the device descriptor failed: %s",
                 esp_err_to_name(err));
        release_and_close(dev, 0, false);
        return;
    }

    if (dev_desc->idVendor != SD_VENDOR_ID ||
        (dev_desc->idProduct != SD_MK2_PRODUCT_ID &&
         dev_desc->idProduct != SD_ORIGINAL_V2_PRODUCT_ID)) {
        ESP_LOGW(TAG, "ignoring USB device VID:PID %04x:%04x",
                 dev_desc->idVendor, dev_desc->idProduct);
        release_and_close(dev, 0, false);
        return;
    }
    ESP_LOGI(TAG, "Stream Deck found (PID 0x%04x)", dev_desc->idProduct);

    err = usb_host_get_active_config_descriptor(dev, &config_desc);
    if (err != ESP_OK || config_desc == NULL) {
        ESP_LOGE(TAG, "reading the configuration descriptor failed: %s",
                 esp_err_to_name(err));
        release_and_close(dev, 0, false);
        return;
    }
    if (!find_hid_interface(config_desc, &hid)) {
        ESP_LOGE(TAG, "no HID interface with an interrupt IN endpoint");
        release_and_close(dev, 0, false);
        return;
    }

    err = usb_host_interface_claim(s_client, dev, hid.number,
                                   hid.alternate);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "claiming HID interface %u failed: %s", hid.number,
                 esp_err_to_name(err));
        release_and_close(dev, hid.number, false);
        return;
    }

    ESP_LOGI(TAG, "HID interface %u, interrupt IN 0x%02x (MPS %d)",
             hid.number, hid.in_addr, hid.in_mps);
    if (hid.has_out) {
        ESP_LOGI(TAG, "interrupt OUT 0x%02x (MPS %d)", hid.out_addr,
                 hid.out_mps);
    } else {
        ESP_LOGW(TAG, "no interrupt OUT endpoint; images use control transfers");
    }

    err = alloc_transfers(dev, &hid);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "allocating USB transfers failed: %s",
                 esp_err_to_name(err));
        release_and_close(dev, hid.number, true);
        return;
    }

    xSemaphoreTake(s_send_lock, portMAX_DELAY);
    s_dev_hdl = dev;
    s_intf_num = hid.number;
    s_ep_in_addr = hid.in_addr;
    s_ep_out_addr = hid.out_addr;
    s_has_ep_out = hid.has_out;
    s_generation++;
    s_out_ctx.generation = s_generation;
    s_ctrl_ctx.generation = s_generation;
    s_out_ctx.in_flight = false;
    s_ctrl_ctx.in_flight = false;
    xSemaphoreGive(s_send_lock);

    s_in_generation = s_generation;
    s_in_running = true;
    s_in_xfer_busy = true;
    err = usb_host_transfer_submit(s_in_xfer);
    if (err != ESP_OK) {
        s_in_xfer_busy = false;
        ESP_LOGE(TAG, "starting the key read failed: %s",
                 esp_err_to_name(err));
        teardown_deck();
        return;
    }

    xEventGroupSetBits(s_events, CONNECTED_BIT);
}

static void host_lib_task(void *arg)
{
    (void)arg;

    for (;;) {
        uint32_t event_flags = 0;
        esp_err_t err = usb_host_lib_handle_events(portMAX_DELAY,
                                                   &event_flags);

        if (err != ESP_OK && err != ESP_ERR_TIMEOUT) {
            ESP_LOGE(TAG, "USB host events failed: %s", esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
}

static void client_task(void *arg)
{
    (void)arg;

    for (;;) {
        esp_err_t err = usb_host_client_handle_events(s_client,
                                                      portMAX_DELAY);

        if (err != ESP_OK && err != ESP_ERR_TIMEOUT) {
            ESP_LOGE(TAG, "USB client events failed: %s",
                     esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(10));
        }

        if (s_dev_gone_pending) {
            s_dev_gone_pending = false;
            if (s_dev_hdl != NULL && s_gone_dev_hdl == s_dev_hdl) {
                ESP_LOGI(TAG, "Stream Deck disconnected");
                teardown_deck();
            }
        }

        if (s_new_dev_pending) {
            s_new_dev_pending = false;
            if (s_dev_hdl == NULL) {
                open_deck(s_new_dev_addr);
            } else {
                ESP_LOGW(TAG, "ignoring another USB device while the Stream Deck is open");
            }
        }
    }
}

static bool create_sync_objects(void)
{
    s_send_lock = xSemaphoreCreateMutex();
    s_send_done = xSemaphoreCreateBinary();
    s_key_queue = xQueueCreate(KEY_QUEUE_LENGTH, sizeof(key_state_t));
    s_events = xEventGroupCreate();

    return s_send_lock != NULL && s_send_done != NULL &&
           s_key_queue != NULL && s_events != NULL;
}

esp_err_t deck_usb_start(void)
{
    if (s_started) {
        return ESP_OK;
    }
    if (s_send_lock == NULL && !create_sync_objects()) {
        ESP_LOGE(TAG, "creating synchronization objects failed");
        return ESP_ERR_NO_MEM;
    }

    usb_host_config_t host_config = {
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
    };
    esp_err_t err = usb_host_install(&host_config);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "USB host install failed: %s", esp_err_to_name(err));
        return err;
    }

    if (!s_client_registered) {
        usb_host_client_config_t client_config = {
            .is_synchronous = false,
            .max_num_event_msg = CLIENT_MAX_EVENT_MSG,
            .async = {
                .client_event_callback = client_event_cb,
                .callback_arg = NULL,
            },
        };
        err = usb_host_client_register(&client_config, &s_client);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "USB client register failed: %s",
                     esp_err_to_name(err));
            return err;
        }
        s_client_registered = true;
    }

    if (xTaskCreate(host_lib_task, "usb_host", HOST_LIB_TASK_STACK, NULL,
                    HOST_LIB_TASK_PRIORITY, NULL) != pdPASS) {
        ESP_LOGE(TAG, "creating the USB host task failed");
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(client_task, "usb_client", CLIENT_TASK_STACK, NULL,
                    CLIENT_TASK_PRIORITY, NULL) != pdPASS) {
        ESP_LOGE(TAG, "creating the USB client task failed");
        return ESP_ERR_NO_MEM;
    }

    s_started = true;
    return ESP_OK;
}

bool deck_usb_wait_connected(TickType_t timeout)
{
    if (s_events == NULL) {
        return false;
    }
    EventBits_t bits = xEventGroupWaitBits(s_events, CONNECTED_BIT, pdFALSE,
                                           pdFALSE, timeout);
    return (bits & CONNECTED_BIT) != 0;
}

int deck_usb_send_feature(const uint8_t *report, size_t len)
{
    int rc;

    if (report == NULL || len == 0 || len > SD_IMAGE_REPORT_SIZE) {
        ESP_LOGE(TAG, "invalid feature report (%u bytes)", (unsigned)len);
        return -1;
    }
    if (s_send_lock == NULL) {
        return -1;
    }

    xSemaphoreTake(s_send_lock, portMAX_DELAY);
    rc = send_feature_locked(report, len);
    xSemaphoreGive(s_send_lock);
    return rc;
}

int deck_usb_write(void *ctx, const uint8_t *data, size_t len)
{
    int rc;

    (void)ctx;

    if (data == NULL || len == 0 || len > SD_IMAGE_REPORT_SIZE) {
        ESP_LOGE(TAG, "invalid image packet (%u bytes)", (unsigned)len);
        return -1;
    }
    if (s_send_lock == NULL) {
        return -1;
    }

    xSemaphoreTake(s_send_lock, portMAX_DELAY);
    rc = write_image_locked(data, len);
    xSemaphoreGive(s_send_lock);
    return rc;
}

bool deck_usb_next_keys(bool pressed[SD_KEY_COUNT], TickType_t timeout)
{
    key_state_t state;

    if (pressed == NULL || s_key_queue == NULL) {
        return false;
    }
    if (xQueueReceive(s_key_queue, &state, timeout) != pdTRUE) {
        return false;
    }
    memcpy(pressed, state.pressed, sizeof state.pressed);
    return true;
}
