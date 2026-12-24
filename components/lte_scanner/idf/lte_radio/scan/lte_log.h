/* SPDX-License-Identifier: AGPL-3.0-or-later */
/* Messages of the scanner, handed to the caller: the IDF log level of an application may hide them. */
#pragma once
#include "lte_radio.h"

void lte_log(int level, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
