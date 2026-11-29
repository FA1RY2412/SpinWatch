#ifndef SPINWATCH_TEXT_OUTPUT_H
#define SPINWATCH_TEXT_OUTPUT_H
/* UART telemetry formats: %s, %u, %lu, %ld and %02x. No allocation. */
void text_output(const char *format, ...);
#endif
