/*
 * Copyright (c) 2021 Nordic Semiconductor ASA
 *
 * SPDX-License-Identifier: LicenseRef-Nordic-5-Clause
 */

#include "app_task.h"

#include <zephyr/logging/log.h>

#include <zephyr/kernel.h>
#include <zephyr/drivers/uart.h>
#include <platform/CHIPDeviceLayer.h>
#include <app-common/zap-generated/attributes/Accessors.h>

#include "main.h"

LOG_MODULE_REGISTER(app, CONFIG_CHIP_APP_LOG_LEVEL);

#if CONFIG_BOARD_BE369

#define KEYPAD_THREAD_STACK_SIZE 1024
#define KEYPAD_THREAD_PRIORITY   5

//-------------------------------------------------------------------------------------------------------------------
#define UART_DEVICE_NODE DT_CHOSEN(be369_keypad_uart)
#define RX_CHUNK_LEN 64
static const struct device *const uart_dev = DEVICE_DT_GET(UART_DEVICE_NODE);
static uint8_t async_keypad_buffer[RX_CHUNK_LEN];

#define RX_HEADER "\xaa\x55"
// we embed the length in the message and check for the whole thing
#define RX_SCHLAGE_BUTTON          "\x04\x20\x03\x18"
#define TX_SCHLAGE_BUTTON_LOCKED   "\x05\x4A\x00\x27\x61"
#define TX_SCHLAGE_BUTTON_UNLOCKED "\x05\x4A\x40\x26\x91"

//-------------------------------------------------------------------------------------------------------------------
typedef enum {
    KEYPAD_SCHLAGE_PRESSED,
} keypad_event_t;

typedef struct {
    keypad_event_t type;
} keypad_msg_t;

#define KEYPAD_MSGQ_LEN 4
alignas(keypad_msg_t) static char keypad_msgq_buf[KEYPAD_MSGQ_LEN * sizeof(keypad_msg_t)];
static struct k_msgq keypad_msgq;

//-------------------------------------------------------------------------------------------------------------------
static volatile bool bolt_locked = false;

//-------------------------------------------------------------------------------------------------------------------
static const char uart_event_str[][21] = { "UART_TX_DONE",
					   "UART_TX_ABORTED",
					   "UART_RX_RDY",
					   "UART_RX_BUF_REQUEST",
					   "UART_RX_BUF_RELEASED",
					   "UART_RX_DISABLED",
					   "UART_RX_STOPPED",
					   "UNDEFINED" };

static void keypad_msg_send(const char* msg, uint32_t msg_len) {
        LOG_DBG("Sending %d", msg_len);
        __ASSERT(msg_len <= 6, "Message is limited to 6 bytes");
        uint8_t msg_buffer[] = "\xFF\xFF\xAA\x55\x00\x00\x00\x00\x00\x00";
        memcpy(&msg_buffer[4], msg, msg_len);
        LOG_HEXDUMP_DBG(msg_buffer, msg_len+4, "TX message dump");
        int rc = uart_tx(uart_dev, msg_buffer, msg_len+4, 0);
        __ASSERT(rc == 0, "TX Failed");
}

static void uart_callback(const struct device *dev, struct uart_event *evt, void *user_data) {
    int rc = -1;
    keypad_msg_t keypad_msg;
        LOG_INF("EVENT: %d %s", evt->type, uart_event_str[(evt->type <= UART_RX_STOPPED) ? evt->type : UART_RX_STOPPED+1]);
        switch(evt->type) {
        case UART_RX_RDY: {

                        LOG_HEXDUMP_DBG(evt->data.rx.buf + evt->data.rx.offset,
                                        evt->data.rx.len, 
                                        "RX_RDY dump");
                        if (strstr((const char *)evt->data.rx.buf + evt->data.rx.offset, RX_HEADER) == NULL) {
                                LOG_ERR("RX_HEADER not found");
                                return;
                        }
                        if (strstr((const char *)evt->data.rx.buf + evt->data.rx.offset, RX_SCHLAGE_BUTTON) != NULL) {
                                LOG_INF("KEYPAD_SCHLAGE_PRESSED");
                                keypad_msg.type = KEYPAD_SCHLAGE_PRESSED;
                                rc = k_msgq_put(&keypad_msgq, &keypad_msg, K_NO_WAIT);
                                __ASSERT(rc == 0, "Message queue put failed");
                        }
                }
                break;
        case UART_RX_BUF_RELEASED:
        case UART_RX_BUF_REQUEST:
                // ignore
                break;
        case UART_RX_STOPPED:
                LOG_ERR("Rx stopped %02x", evt->data.rx_stop.reason);
                break;
        case UART_RX_DISABLED:
                uart_rx_enable(uart_dev, async_keypad_buffer, RX_CHUNK_LEN, 25000);
                break;
        default:
                break;
        }
}

static void keypad_thread_entry(void *p1, void *p2, void *p3) {
        k_msgq_init(&keypad_msgq, keypad_msgq_buf, sizeof(keypad_msg_t), KEYPAD_MSGQ_LEN);

  uart_callback_set(uart_dev, uart_callback, (void *)uart_dev);
  uart_rx_enable(uart_dev, async_keypad_buffer, RX_CHUNK_LEN, 25000);

  while (true) {
        keypad_msg_t keypad_data;
        k_msgq_get(&keypad_msgq, &keypad_data, K_FOREVER);
#if 0
        // 1. Perform blocking sensor reads or custom work here
        int16_t measuredValue = 2350; // Example: 23.50 °C

        // 2. Safely pass the result to the Matter thread to update attributes
        chip::DeviceLayer::SystemLayer().ScheduleLambda([measuredValue]() {
            chip::app::Clusters::TemperatureMeasurement::Attributes::MeasuredValue::Set(
                /* endpoint */ 1, measuredValue);
        });
#endif
	LOG_DBG("Event type %d", keypad_data.type);
        switch(keypad_data.type) {
                case KEYPAD_SCHLAGE_PRESSED:
                    if (bolt_locked) {
                        keypad_msg_send(TX_SCHLAGE_BUTTON_LOCKED, sizeof(TX_SCHLAGE_BUTTON_LOCKED)-1);
                    } else {
                        keypad_msg_send(TX_SCHLAGE_BUTTON_UNLOCKED, sizeof(TX_SCHLAGE_BUTTON_UNLOCKED)-1);
                    }
                    break;
        }
    }
}

K_THREAD_DEFINE(keypad_worker_task,
		KEYPAD_THREAD_STACK_SIZE,
                keypad_thread_entry,
		NULL,
		NULL,
		NULL,
                KEYPAD_THREAD_PRIORITY,
		0,
		0);
#endif

int main() {
	CHIP_ERROR err = AppTask::Instance().StartApp();

	LOG_ERR("Exited with code %" CHIP_ERROR_FORMAT, err.Format());
	return err == CHIP_NO_ERROR ? EXIT_SUCCESS : EXIT_FAILURE;
}
