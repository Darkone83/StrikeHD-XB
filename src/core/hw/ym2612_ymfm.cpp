// YM2612 via ymfm (BSD-3, Aaron Giles). Timers are counted in chip clocks
// per generated sample, so the chip stays deterministic with the rest of the
// hardware model.
#include "ymfm_opn.h"
#include "ym2612.h"

namespace {

class intf : public ymfm::ymfm_interface {
public:
    int32_t timer[2] = { -1, -1 };   // remaining clocks, -1 = stopped
    void ymfm_set_timer(uint32_t tnum, int32_t duration) override { timer[tnum] = duration; }
    bool tick(int32_t clocks)
    {
        bool fired = false;
        for (int t = 0; t < 2; t++) {
            if (timer[t] < 0) continue;
            timer[t] -= clocks;
            if (timer[t] <= 0) {
                int32_t over = -timer[t];
                timer[t] = -1;
                fired = true;
                m_engine->engine_timer_expired(t);   // re-arms via ymfm_set_timer
                if (timer[t] > 0) timer[t] -= over;
            }
        }
        return fired;
    }
};

alignas(intf) unsigned char interfaceSpace[sizeof(intf)];
alignas(ymfm::ym2612) unsigned char chipSpace[sizeof(ymfm::ym2612)];
intf *g_intf;
ymfm::ym2612 *g_chip;

}  // namespace

extern "C" void ym_init(void)
{
    g_intf = new (ym_storage{interfaceSpace}) intf();
    g_chip = new (ym_storage{chipSpace}) ymfm::ym2612(*g_intf);
    ym_reset();
}

extern "C" void ym_reset(void)
{
    g_intf->timer[0] = g_intf->timer[1] = -1;
    g_chip->reset();
}

extern "C" void ym_write(int port, uint8_t v) { g_chip->write(port & 3, v); }

extern "C" uint8_t ym_status(void) { return g_chip->read_status(); }

extern "C" uint32_t ym_quiet(void)
{
    uint32_t first = 0xffffffffu;
    for (int t = 0; t < 2; t++) {
        if (g_intf->timer[t] < 0) continue;
        uint32_t n = ((uint32_t)g_intf->timer[t] + 143) / 144;
        if (!n) n = 1;
        if (n < first) first = n;
    }
    return first;
}

extern "C" int ym_sample(int32_t out[2])
{
    ymfm::ym2612::output_data o;
    g_chip->generate(&o, 1);
    const bool fired = g_intf->tick(144);
    out[0] = o.data[0];
    out[1] = o.data[1];
    return fired;
}
