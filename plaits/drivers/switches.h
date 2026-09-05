// Copyright 2016 Emilie Gillet.
//
// Author: Emilie Gillet (emilie.o.gillet@gmail.com)
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
// 
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
// 
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
// THE SOFTWARE.
// 
// See http://creativecommons.org/licenses/MIT/ for more information.
//
// -----------------------------------------------------------------------------
//
// Driver for the 2 switches.

#ifndef PLAITS_DRIVERS_SWITCHES_H_
#define PLAITS_DRIVERS_SWITCHES_H_

#include "stmlib/stmlib.h"

#if defined(PLAITSHW_BRAINS)
#include <stm32h7xx.h>
#include "plaits/drivers/brains_pins.h"
#else
#include <stm32f37x_conf.h>
#endif

namespace plaits {

enum Switch {
  SWITCH_ROW_1,
  SWITCH_ROW_2,
  SWITCH_LAST
};
  
class Switches {
 public:
  Switches() { }
  ~Switches() { }
  
  void Init();
  void Debounce();
  
  inline bool released(Switch s) const {
    return switch_state_[s] == 0x7f;
  }
  
  inline bool just_pressed(Switch s) const {
    return switch_state_[s] == 0x80;
  }

  inline bool pressed(Switch s) const {
    return switch_state_[s] == 0x00;
  }
  
  inline bool pressed_immediate(Switch s) const {
#if defined(PLAITSHW_BRAINS)
    if (s == SWITCH_ROW_1) {
      return !(GPIOD->IDR & kBrainsButtonLeftPin);
    } else if (s == SWITCH_ROW_2) {
      return !(GPIOD->IDR & kBrainsButtonRightPin);
    } else {
      return false;
    }
#else
    if (s == SWITCH_ROW_1) {
      return !GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_7);
    } else if (s == SWITCH_ROW_2) {
      return !GPIO_ReadInputDataBit(GPIOB, GPIO_Pin_6);
    } else {
      return false;
    }
#endif
  }
  
 private:
  uint8_t switch_state_[SWITCH_LAST];
  
  DISALLOW_COPY_AND_ASSIGN(Switches);
};

}  // namespace plaits

#endif  // PLAITS_DRIVERS_SWITCHES_H_
