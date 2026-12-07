#ifndef APPLICATION_USER_CORE_AUDIO_FILTERS_H_
#define APPLICATION_USER_CORE_AUDIO_FILTERS_H_

#include <stdint.h>

void applyFilterButterworthLowPass100HzStereo(const uint16_t *inStereo, uint16_t *outStereo, uint16_t lengthHalfwords);
void applyFilterButterworthLowPass100HzMono(const uint16_t *inMono, uint16_t *outMono, uint16_t length);

#endif
