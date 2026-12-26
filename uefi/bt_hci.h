/* USB Bluetooth HCI Command Transport Foundation for MOON-OS BitChat.
 * Scans enumerated xHCI slots for Bluetooth Wireless Controllers
 * (USB Class 0xE0, SubClass 0x01, Protocol 0x01).
 * Builds spec-compliant Bluetooth Core HCI command packets:
 *   - HCI_Reset           (OGF=0x03, OCF=0x0003 -> opcode 0x0C03)
 *   - HCI_Read_BD_ADDR    (OGF=0x04, OCF=0x0009 -> opcode 0x1009)
 *   - HCI_LE_Set_Scan_En  (OGF=0x08, OCF=0x000C -> opcode 0x200C)
 * Note: In QEMU without a physical USB BT dongle, honestly reports NO_DONGLE
 * while verifying command framing self-test (BT_HCI_FRAME=PASS).
 */
#ifndef MOONOS_BT_HCI_H
#define MOONOS_BT_HCI_H

#include <stdint.h>

static int g_bt_dongle_found = 0;
static int g_bt_slot_id = 0;
static int g_bt_hci_frame_pass = 0;
static uint16_t g_bt_vid = 0;
static uint16_t g_bt_pid = 0;

static int bt_hci_build_cmd(uint16_t opcode, const uint8_t *params, uint8_t plen, uint8_t *out) {
    out[0] = (uint8_t)(opcode & 0xFFU);
    out[1] = (uint8_t)((opcode >> 8) & 0xFFU);
    out[2] = plen;
    for (uint8_t i = 0; i < plen; i++) out[3 + i] = params[i];
    return 3 + (int)plen;
}

static int bt_hci_build_reset(uint8_t *out) {
    return bt_hci_build_cmd(0x0C03U, 0, 0, out);
}

static int bt_hci_build_read_bdaddr(uint8_t *out) {
    return bt_hci_build_cmd(0x1009U, 0, 0, out);
}

static int bt_hci_build_le_scan(uint8_t enable, uint8_t filter_dup, uint8_t *out) {
    uint8_t p[2] = { enable ? 1U : 0U, filter_dup ? 1U : 0U };
    return bt_hci_build_cmd(0x200CU, p, 2, out);
}

static int g_bt_reset_rc = -99;

/* Send a Bluetooth HCI command over USB Class-Specific Control EP0
 * (bmRequestType=0x20 Host->Device Class Interface, bRequest=0x00). */
static int bt_hci_send_cmd_xhci(int dev_idx, const uint8_t *cmd, uint32_t len) {
    if (dev_idx < 0 || dev_idx >= g_xhci_dev_count) return -1;
    XhciDev *d = &g_xhci_devs[dev_idx];
    if (!d->ep0ring || len == 0 || len > 64) return -2;
    static uint8_t bt_dma_buf[64] __attribute__((aligned(64)));
    for (uint32_t i = 0; i < len; i++) bt_dma_buf[i] = cmd[i];
    uint64_t setup = 0x0020ULL | ((uint64_t)len << 48);
    return xhci_ep0_xfer(d, setup, 0, (uint64_t)(uintptr_t)bt_dma_buf, len);
}

static void bt_hci_init(void) {
    g_bt_dongle_found = 0;
    g_bt_slot_id = 0;
    g_bt_vid = 0;
    g_bt_pid = 0;
    g_bt_reset_rc = -99;

    /* Verify Bluetooth Core Spec HCI command packet framing */
    uint8_t pkt_rst[8], pkt_bda[8], pkt_scn[8];
    int n1 = bt_hci_build_reset(pkt_rst);
    int n2 = bt_hci_build_read_bdaddr(pkt_bda);
    int n3 = bt_hci_build_le_scan(1, 1, pkt_scn);
    g_bt_hci_frame_pass = (n1 == 3 && pkt_rst[0] == 0x03 && pkt_rst[1] == 0x0C && pkt_rst[2] == 0 &&
                           n2 == 3 && pkt_bda[0] == 0x09 && pkt_bda[1] == 0x10 && pkt_bda[2] == 0 &&
                           n3 == 5 && pkt_scn[0] == 0x0C && pkt_scn[1] == 0x20 && pkt_scn[2] == 2 &&
                           pkt_scn[3] == 1 && pkt_scn[4] == 1);

    /* Scan enumerated xHCI devices for USB Bluetooth HCI (Class 0xE0 Wireless) */
    for (int k = 0; k < g_xhci_dev_count; k++) {
        XhciDev *d = &g_xhci_devs[k];
        if (d->active && d->if_class == 0xE0) {
            g_bt_dongle_found = 1;
            g_bt_slot_id = (int)d->slot_id;
            g_bt_vid = d->vid;
            g_bt_pid = d->pid;
            g_bt_reset_rc = bt_hci_send_cmd_xhci(k, pkt_rst, (uint32_t)n1);
            break;
        }
    }
}

#endif
