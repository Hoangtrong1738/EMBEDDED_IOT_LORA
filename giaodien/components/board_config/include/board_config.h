#pragma once
/*
 * Cau hinh phan cung bo HMI Offline - DOIT ESP32 DEVKIT V1 (4MB Flash)
 * Man hinh TFT ILI9341 ngang 320x240 + cam ung XPT2046
 * Giao tiep UART2 voi ESP32-S3 Gateway (GW TX2=IO15/RX2=IO16 <-> HMI RX2=IO16/TX2=IO17)
 */

/* ---- Bus SPI2 (HSPI IOMUX 80MHz) rieng cho ILI9341 (toi uu di mach 1 lop song song) ---- */
#define LCD_SPI_HOST            SPI2_HOST
#define LCD_PIN_SCLK            14      /* HSPI IOMUX CLK - 80 MHz native */
#define LCD_PIN_MOSI            13      /* HSPI IOMUX MOSI - 80 MHz native */

/* ---- Man hinh TFT ILI9341 ---- */
#define LCD_PIN_CS              23
#define LCD_PIN_DC              21
#define LCD_PIN_RST             22
#define LCD_PIN_BL              26      /* PWM LEDC dieu chinh do sang 30%/60%/100% */

#define LCD_H_RES               320
#define LCD_V_RES               240
#define LCD_LOGICAL_H_RES       LCD_H_RES
#define LCD_LOGICAL_V_RES       LCD_V_RES
#define LCD_SPI_HZ              (80 * 1000 * 1000)

/* Double LVGL DMA buffer: 320 x 40 x 2B x 2 = 51.2 KB SRAM (giam 50% so ngat DMA) */
#define LCD_BUF_LINES           40

/* Raw color test da xac nhan huong ngang voi swap_xy=0. */
#define LCD_BGR_ORDER           0
#define LCD_INVERT_COLOR        0
#define LCD_SWAP_XY             0
#define LCD_MIRROR_X            1
#define LCD_MIRROR_Y            0

/* PWM den nen GPIO4 */
#define LCD_BL_LEDC_TIMER       LEDC_TIMER_0
#define LCD_BL_LEDC_MODE        LEDC_LOW_SPEED_MODE
#define LCD_BL_LEDC_CHANNEL     LEDC_CHANNEL_0
#define LCD_BL_LEDC_FREQ_HZ     5000

/* ---- Cam ung dien tro XPT2046 tren bus SPI3 (VSPI) rieng (thang hang 1-1 voi Jump TFT) ---- */
#define TOUCH_SPI_HOST          SPI3_HOST
#define TOUCH_PIN_SCLK          25
#define TOUCH_PIN_MOSI          32
#define TOUCH_PIN_MISO          35      /* Input-only, khop T_DO */
#define TOUCH_PIN_CS            33      /* Keo HIGH truoc khi init LCD */
#define TOUCH_PIN_IRQ           19      /* Active LOW, internal pull-up */
#define TOUCH_SPI_HZ            (1 * 1000 * 1000)
#define TOUCH_SAMPLE_COUNT      5       /* Loc trung vi 5 mau lien tiep */
#define TOUCH_Z1_MIN            70      /* Nguong ap luc cham toi thieu */

/* Mapping XPT2046 theo huong ngang 320x240; can xac nhan huong cham tren phan cung. */
#define TOUCH_SWAP_XY           1
#define TOUCH_MIRROR_X          1
#define TOUCH_MIRROR_Y          1
#define TOUCH_RAW_X_MIN         220
#define TOUCH_RAW_X_MAX         3850
#define TOUCH_RAW_Y_MIN         240
#define TOUCH_RAW_Y_MAX         3820

/* ---- UART2 giao tiep 2 chieu voi ESP32-S3 Gateway ---- */
#define HMI_UART_NUM            UART_NUM_2
#define HMI_UART_RX_PIN         16      /* Noi vao GPIO15 (TX2) cua ESP32-S3 GW */
#define HMI_UART_TX_PIN         17      /* Noi vao GPIO16 (RX2) cua ESP32-S3 GW */
#define HMI_UART_BAUD_RATE      115200
#define HMI_UART_RX_BUF_SIZE    1024
#define HMI_UART_TX_BUF_SIZE    512

/* ---- Phan bo tac vu Dual-Core ---- */
#define LVGL_TASK_CORE          1
#define LVGL_TASK_PRIO          3
#define UART_TASK_CORE          0
#define UART_TASK_PRIO          4
