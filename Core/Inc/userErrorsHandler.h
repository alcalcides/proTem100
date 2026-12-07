/*
 * userErrorsHandler.h
 *
 *  Created on: 26 de nov. de 2026
 */

#ifndef APPLICATION_USER_CORE_USER_ERRORS_HANDLER_H_
#define APPLICATION_USER_CORE_USER_ERRORS_HANDLER_H_

#include "main.h"

extern volatile int16_t ERROR_CODE;
void userErrorHandler(int16_t code);

#endif /* APPLICATION_USER_CORE_USER_ERRORS_HANDLER_H_ */
