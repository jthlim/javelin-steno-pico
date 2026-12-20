//---------------------------------------------------------------------------

#include "javelin/hal/gpio.h"
#include <hardware/gpio.h>
#include <hardware/pwm.h>

//---------------------------------------------------------------------------

void Gpio::SetInputPin(int pin, Pull pull) {
  gpio_init(pin);
  gpio_set_dir(pin, GPIO_IN);
  switch (pull) {
  case Pull::NONE:
    gpio_disable_pulls(pin);
    break;
  case Pull::DOWN:
    gpio_pull_down(pin);
    break;
  case Pull::UP:
    gpio_pull_up(pin);
    break;
  }
}

bool Gpio::GetPin(int pin) { return gpio_get(pin) != 0; }

void Gpio::SetPin(int pin, bool value) {
  gpio_put(pin, value);
  gpio_set_dir(pin, GPIO_OUT);
  if (gpio_get_function(pin) != GPIO_FUNC_SIO) {
    gpio_set_function(pin, GPIO_FUNC_SIO);
  }
}

void Gpio::SetPinDutyCycle(int pin, int dutyCycle) {
  if (dutyCycle < 0) {
    dutyCycle = 0;
  } else if (dutyCycle > 100) {
    dutyCycle = 100;
  }
  const uint32_t slice_num = pwm_gpio_to_slice_num(pin);
  pwm_set_wrap(slice_num, 99);
  pwm_set_gpio_level(pin, dutyCycle);
  pwm_set_enabled(slice_num, true);
  gpio_set_function(pin, GPIO_FUNC_PWM);
}

//---------------------------------------------------------------------------
