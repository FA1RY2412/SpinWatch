#include "limit_input.h"
bool limit_input_read(const LimitInput *input, uint16_t *sample) {
    if (!input || !sample || !input->prepare || !input->begin || !input->sample || !input->end || !input->invalidate) return false;
    if (!input->prepare(input->context)) { input->invalidate(input->context); return false; }
    uint16_t candidate = 0;
    bool started = input->begin(input->context);
    bool converted = started && input->sample(input->context, &candidate);
    bool stopped = input->end(input->context);
    if (!converted || !stopped || candidate > 4095u) {
        input->invalidate(input->context);
        return false;
    }
    *sample = candidate;
    return true;
}
