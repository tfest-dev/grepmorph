/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Freestanding static-analysis fixture. No system calls or C runtime. */
const char message[] = "Lantern colour unavailable";
const char spare[] = "Unused shade sample";
const char duplicates[] = "swatch A\0swatch B";
const unsigned short unrelated_sample_count = 12000;
volatile unsigned long observed;
void (*volatile optional_hook)(void);

__declspec(noinline) void note(const char *text) {
    observed = (unsigned char)text[0];
}

__declspec(noinline) unsigned long report_colour(void) {
    note(message);
    if(optional_hook) optional_hook();
    return observed;
}

void start(void) {
    observed = report_colour() + 1;
}
