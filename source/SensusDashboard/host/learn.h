/* SPDX-License-Identifier: MIT */
#pragma once
void learn_init(void);
void learn_poll(void);
void learn_live(const unsigned char *car, const unsigned char *ext, int has_ext);
int dashboard_snapshot(unsigned char *car, unsigned char *ext, int *has_ext);
