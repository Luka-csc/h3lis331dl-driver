#include "app.h"
#include "h3lis331dl.h"
#include "stm32f1xx_hal.h"
#include "stm32f1xx_hal_gpio.h"
#include "usbd_cdc_if.h"
#include "usbd_def.h"
#include <cinttypes>

constexpr uint8_t H3LIS_CTRL1_CONFIG = H3LIS_PM_NORMAL | H3LIS_DR_50HZ | H3LIS_AXES_XYZ;
constexpr uint8_t samples = 50;
constexpr uint16_t ONE_G_MG = 1000;
constexpr uint8_t CAL_DELAY_MS = 20;

extern USBD_HandleTypeDef hUsbDeviceFS;

static void fail(void) {
    HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET); // keep led on if check fails

    while(1) {}
}

void app_main(void) {
    uint8_t data;
    HAL_StatusTypeDef check;

    int32_t x_data, y_data, z_data;
    int32_t x_off = 0, y_off = 0, z_off = 0;

    char buf[64];

    check = h3lis_write_reg(H3LIS_REG_CTRL_REG1, H3LIS_CTRL1_CONFIG);
    if (check != HAL_OK) fail();

    check = h3lis_read_reg(H3LIS_REG_CTRL_REG1, &data);
    if (check != HAL_OK) fail();
    if (data != H3LIS_CTRL1_CONFIG) fail();

    HAL_Delay(2000);

    int samples = 50;
    for (int i = 0; i < samples; i++) {
        check = h3lis_read_accel_mg(&x_data, &y_data, &z_data);
        if (check != HAL_OK) fail();

        x_off += x_data;
        y_off += y_data;
        z_off += z_data;

        HAL_Delay(CAL_DELAY_MS);
    }

    x_off = x_off / samples;
    y_off = y_off / samples;
    z_off = (z_off / samples) - ONE_G_MG;

    while(1) {
        uint8_t usb_status = 0xFF;
        check = h3lis_read_accel_mg(&x_data, &y_data, &z_data);
        if (check != HAL_OK) fail();

        x_data = x_data - x_off;
        y_data = y_data - y_off;
        z_data = z_data - z_off;

        int length = snprintf(buf, sizeof(buf), "X: %" PRId32 " Y: %" PRId32 " Z: %" PRId32 "\r\n", x_data, y_data, z_data);
        if (length > 0 && length < static_cast<int>(sizeof(buf))) {
            if (hUsbDeviceFS.dev_state == USBD_STATE_CONFIGURED) {
                usb_status  = CDC_Transmit_FS(reinterpret_cast<uint8_t*>(buf), static_cast<uint16_t>(length)); 
            }
        } else {
            fail();
        }

        HAL_Delay(100);
        if (usb_status == USBD_OK) HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
        if (usb_status == USBD_BUSY) HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET); //off
        if (usb_status == USBD_FAIL) HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET); //on

    }
}