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
#define RX_SCHLAGE_BUTTON "\x04\x20\x03\x18"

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
static const char uart_event_str[][21] = { "UART_TX_DONE",
					   "UART_TX_ABORTED",
					   "UART_RX_RDY",
					   "UART_RX_BUF_REQUEST",
					   "UART_RX_BUF_RELEASED",
					   "UART_RX_DISABLED",
					   "UART_RX_STOPPED",
					   "UNDEFINED" };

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
#if 0
        // 1. Perform blocking sensor reads or custom work here
        int16_t measuredValue = 2350; // Example: 23.50 °C

        // 2. Safely pass the result to the Matter thread to update attributes
        chip::DeviceLayer::SystemLayer().ScheduleLambda([measuredValue]() {
            chip::app::Clusters::TemperatureMeasurement::Attributes::MeasuredValue::Set(
                /* endpoint */ 1, measuredValue);
        });
#endif
	LOG_ERR("uart22 loop");
        k_sleep(K_SECONDS(10));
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
