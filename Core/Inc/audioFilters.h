/*
 * audioFiles.h
 *
 *  Created on: 30 de nov. de 2026
 *      Author: isabe
 */

#ifndef APPLICATION_USER_CORE_AUDIOFILES_H_
#define APPLICATION_USER_CORE_AUDIOFILES_H_

#include <stdint.h>

void applyFilterLowPass400HzStereo(const uint16_t *inStereo, uint16_t *outStereo, uint16_t lengthHalfwords);
void applyFilterLowPass400HzMono(const uint16_t *inMono, uint16_t *outMono, uint16_t length);
void feedFilterLowPass400HzStereo(uint16_t *stereoInOut, uint16_t lengthHalfwords, uint8_t enable);

#endif /* APPLICATION_USER_CORE_AUDIOFILES_H_ */
