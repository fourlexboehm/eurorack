#include <stdbool.h>

#if defined(PLAITSHW_BRAINS)
#include <stm32h7xx_hal.h>
#include <stm32h7xx.h>

extern volatile uint32_t g_usb_midi_diag[16];
#endif

void TinyUsbPortInit(void) {
#if defined(PLAITSHW_BRAINS)
  static bool initialized = false;
  ++g_usb_midi_diag[13];
  if (initialized) {
    return;
  }
  initialized = true;

  __HAL_RCC_USB2_OTG_FS_FORCE_RESET();
  __HAL_RCC_USB2_OTG_FS_RELEASE_RESET();

  __HAL_RCC_GPIOA_CLK_ENABLE();

  GPIO_InitTypeDef gpio = {0};

  // PA11/PA12: USB DM/DP.
  gpio.Pin = GPIO_PIN_11 | GPIO_PIN_12;
  gpio.Mode = GPIO_MODE_AF_PP;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  gpio.Alternate = GPIO_AF10_OTG1_FS;
  HAL_GPIO_Init(GPIOA, &gpio);

  // PA9: VBUS sense pin. We do not rely on sensing, but keep it configured.
  gpio.Pin = GPIO_PIN_9;
  gpio.Mode = GPIO_MODE_INPUT;
  gpio.Pull = GPIO_NOPULL;
  gpio.Speed = GPIO_SPEED_FREQ_LOW;
  gpio.Alternate = 0;
  HAL_GPIO_Init(GPIOA, &gpio);

  // 48MHz USB clock from PLL3.
  RCC_PeriphCLKInitTypeDef periph = {0};
  periph.PeriphClockSelection = RCC_PERIPHCLK_USB;
  periph.PLL3.PLL3M = 8;
  periph.PLL3.PLL3N = 384;
  periph.PLL3.PLL3P = 2;
  periph.PLL3.PLL3Q = 8;
  periph.PLL3.PLL3R = 2;
  periph.PLL3.PLL3RGE = RCC_PLL3VCIRANGE_0;
  periph.PLL3.PLL3VCOSEL = RCC_PLL3VCOWIDE;
  periph.PLL3.PLL3FRACN = 0;
  periph.UsbClockSelection = RCC_USBCLKSOURCE_PLL3;
  g_usb_midi_diag[14] = HAL_RCCEx_PeriphCLKConfig(&periph);

  HAL_PWREx_EnableUSBVoltageDetector();
  __HAL_RCC_USB2_OTG_FS_CLK_ENABLE();

#if defined(RCC_AHB1LPENR_USB2OTGFSULPILPEN)
  RCC->AHB1LPENR &= ~RCC_AHB1LPENR_USB2OTGFSULPILPEN;
#endif

  HAL_NVIC_SetPriority(OTG_FS_IRQn, 1, 0);
  HAL_NVIC_EnableIRQ(OTG_FS_IRQn);
#endif
}
