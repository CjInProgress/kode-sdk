/* SPDX-License-Identifier: GPL-3.0-or-later */
/**
 * @file display_jpeg.h
 * @brief Package-private: AO_Display's side of display_jpeg_encode() and display_jpeg_decode().
 */
#ifndef DISPLAY_JPEG_H_
#define DISPLAY_JPEG_H_

#include "sdkconfig.h"

#include "kqp.h"

#if defined(CONFIG_KODE_JPEG)
/**
 * @brief Run a request's work and answer it. AO_Display's step.
 *
 * A request whose asker stopped waiting is dropped unanswered.
 *
 * @param q The request.
 */
void display_jpeg_answer(DisplayJpegReqEvt const *q);
#endif

#endif /* DISPLAY_JPEG_H_ */
