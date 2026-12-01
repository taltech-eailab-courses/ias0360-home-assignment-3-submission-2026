#ifndef DIGIT_RECOGNITION_HPP
#define DIGIT_RECOGNITION_HPP

extern "C" {
#include "LCD_Touch.h"
}

#include "model.h"

void digit_recognition_init(INFERENCE* inference);
void digit_recognition_core1();
bool digit_recognition_authenticate(Model& model, INFERENCE& inference);

#endif
