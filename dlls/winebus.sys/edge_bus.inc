/* SPDX-License-Identifier: LGPL-2.1-or-later
 * Included by winebus.sys/bus_obelisk.c. Retain its lifetime, lock, removal
 * and reconnect handling, but expose the USB device without an XInput PDO. */
#include "edge_wire.h"

struct edge_device
{
    struct obelisk_device base;
    struct edge_added info;
};

static NTSTATUS edge_descriptor(struct unix_device *iface, BYTE *buffer, UINT length, UINT *out_length)
{
    struct edge_device *edge = (struct edge_device *)iface;
    *out_length = edge->info.size;
    if (length < *out_length) return STATUS_BUFFER_TOO_SMALL;
    memcpy(buffer, edge->info.descriptor, *out_length);
    return STATUS_SUCCESS;
}

/* Output is queued like the existing rumble command. There is no hardware
 * acknowledgement in the socket protocol. Never send feature writes. */
static void edge_output(struct unix_device *iface, HID_XFER_PACKET *packet, IO_STATUS_BLOCK *io)
{
    struct edge_packet out;
    io->Information = 0;
    io->Status = STATUS_INVALID_PARAMETER;
    if (packet->reportId != 2 || packet->reportBufferLen != sizeof(out.data) ||
        !packet->reportBuffer || packet->reportBuffer[0] != 2) return;
    memcpy(out.data, packet->reportBuffer, sizeof(out.data));
    pthread_mutex_lock(&obelisk_cs);
    out.gamepad_id = impl_from_unix_device(iface)->gamepad_id;
    io->Status = STATUS_DEVICE_NOT_CONNECTED;
    if (out.gamepad_id && service_send(EDGE_OUTPUT, &out, sizeof(out)))
    {
        io->Information = sizeof(out.data);
        io->Status = STATUS_SUCCESS;
    }
    pthread_mutex_unlock(&obelisk_cs);
}

static void edge_unsupported(struct unix_device *iface, HID_XFER_PACKET *packet, IO_STATUS_BLOCK *io)
{
    io->Information = 0;
    io->Status = STATUS_NOT_SUPPORTED;
}

/* Immutable snapshots acquired from this device at connection time. */
static void edge_feature(struct unix_device *iface, HID_XFER_PACKET *packet, IO_STATUS_BLOCK *io)
{
    struct edge_added *info = &((struct edge_device *)iface)->info;
    const BYTE *data;
    UINT length;

    edge_unsupported(iface, packet, io);
    switch (packet->reportId)
    {
    case 0x05: data = info->calibration; length = sizeof(info->calibration); break;
    case 0x09: data = info->pairing; length = sizeof(info->pairing); break;
    case 0x20: data = info->firmware; length = sizeof(info->firmware); break;
    default: return;
    }
    if (data[0] != packet->reportId) return;
    if (!packet->reportBuffer || packet->reportBufferLen < length)
    {
        io->Status = STATUS_BUFFER_TOO_SMALL;
        return;
    }
    memcpy(packet->reportBuffer, data, length);
    io->Information = length;
    io->Status = STATUS_SUCCESS;
}

static const struct raw_device_vtbl edge_vtbl =
{
    obelisk_device_destroy,
    obelisk_device_start,
    obelisk_device_stop,
    edge_descriptor,
    edge_output,
    edge_feature,
    edge_unsupported,
};

static void edge_add(const struct edge_added *info)
{
    const struct si_ev_added *pad = &info->device;
    struct device_desc desc =
    {
        .vid = pad->vendor, .pid = pad->product, .version = pad->version,
        .input = -1, .uid = pad->gamepad_id, .bus_type = BUS_TYPE_USB,
        .is_hidraw = TRUE,
        .manufacturer = {'S','o','n','y',0},
    };
    struct edge_device *edge;
    struct unix_device *iface;

    if (pad->vendor != EDGE_VENDOR || pad->product != EDGE_PRODUCT || pad->bus != SI_BUS_USB ||
        !pad->gamepad_id || find_device(pad->gamepad_id) ||
        !info->size || info->size > sizeof(info->descriptor) ||
        !memchr(pad->name, 0, sizeof(pad->name)) || !memchr(pad->serial, 0, sizeof(pad->serial))) return;

#ifdef EDGE_AS_DUALSENSE
    /* Match standard DualSense only at Windows enumeration. The source
     * and every packet are still the original, validated USB Edge. */
    desc.pid = 0x0ce6;
#endif

    ntdll_umbstowcs(pad->name, strlen(pad->name) + 1, desc.product, ARRAY_SIZE(desc.product) - 1);
    ntdll_umbstowcs(pad->serial, strlen(pad->serial) + 1, desc.serialnumber, ARRAY_SIZE(desc.serialnumber) - 1);
    if (!(edge = raw_device_create(&edge_vtbl, sizeof(*edge)))) return;
    edge->info = *info;
    edge->base.gamepad_id = pad->gamepad_id;
    iface = &edge->base.unix_device;
    list_add_tail(&device_list, &iface->entry);
    bus_event_queue_device_created(&event_queue, iface, &desc);
}

static void edge_input(const struct edge_packet *packet)
{
    BYTE data[sizeof(packet->data)];
    struct obelisk_device *pad = find_device(packet->gamepad_id);
    if (!packet->gamepad_id || !pad || pad->unix_device.vtbl != &edge_vtbl ||
        !pad->started || packet->data[0] != 1) return;
    memcpy(data, packet->data, sizeof(data));
    bus_event_queue_input_report(&event_queue, &pad->unix_device, data, sizeof(data));
}
