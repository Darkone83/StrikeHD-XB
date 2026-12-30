// Per-port handles and asynchronous motor feedback from Darkone83/PokeRBXB.
// Feedback lives in static storage until XInputClose cancels pending work.
#include <xtl.h>
#include "platform.h"
#include "core/desert_game.h"
namespace xb {
static HANDLE g_pads[4];
static int g_last_port = -1;
/* Feedback must outlive XInputSetState: RXDK can finish it asynchronously.
   Each pad owns its own buffer; never clear or reuse a pending request. */
static XINPUT_FEEDBACK g_feedback[4];
static unsigned g_motor_left[4], g_motor_right[4];
static unsigned g_sent_left[4], g_sent_right[4];
static DWORD g_rumble_start[4], g_rumble_duration[4];

static void PumpRumble() {
    const DWORD now = GetTickCount();
    for (int i = 0; i < 4; ++i) {
        if (!g_pads[i])continue;
        if ((g_rumble_duration[i] &&
            (DWORD)(now - g_rumble_start[i]) >= g_rumble_duration[i])) {
            g_motor_left[i] = g_motor_right[i] = 0;
            g_rumble_duration[i] = 0;
        }
        if (g_feedback[i].Header.dwStatus == ERROR_IO_PENDING)continue;
        if (g_motor_left[i] == g_sent_left[i] &&
            g_motor_right[i] == g_sent_right[i])continue;
        ZeroMemory(&g_feedback[i], sizeof(g_feedback[i]));
        g_feedback[i].Rumble.wLeftMotorSpeed = (WORD)g_motor_left[i];
        g_feedback[i].Rumble.wRightMotorSpeed = (WORD)g_motor_right[i];
        const DWORD result = XInputSetState(g_pads[i], &g_feedback[i]);
        if (result == ERROR_SUCCESS || result == ERROR_IO_PENDING) {
            g_sent_left[i] = g_motor_left[i];
            g_sent_right[i] = g_motor_right[i];
        }
    }
}
static void stopRumble() {
    for (int i = 0; i < 4; ++i) {
        g_motor_left[i] = g_motor_right[i] = 0;
        g_rumble_duration[i] = 0;
    }
    PumpRumble();
}

void initInput() {
    XDEVICE_PREALLOC_TYPE t;
    ZeroMemory(&t,sizeof(t));
    t.DeviceType=XDEVICE_TYPE_GAMEPAD;
    t.dwPreallocCount=4;
    XInitDevices(1,&t);
}
void closeInput() {
    stopRumble();
    for (int i=0;i<4;++i) {
        if (g_pads[i]) { XInputClose(g_pads[i]); g_pads[i]=NULL; }
    }
    g_last_port=-1;
}
void pulse() {
    if (g_last_port<0) return;
    int i=g_last_port;
    g_motor_left[i]=20000;
    g_motor_right[i]=12000;
    g_rumble_duration[i]=180;
    g_rumble_start[i]=GetTickCount();
    PumpRumble();
}

bench::U32 poll(int& activePort, bool& changed, unsigned& pad, bool& back) {
    pad=0;
    back=false;
    const DWORD present = XGetDevices(XDEVICE_TYPE_GAMEPAD);
    int port = -1;
    for (int i = 0; i < 4; ++i) {
        const int inserted = (present & (1u << i)) != 0;
        if (!inserted && g_pads[i]) {
            XInputClose(g_pads[i]); g_pads[i] = NULL;
            g_motor_left[i] = g_motor_right[i] = 0;
            g_sent_left[i] = g_sent_right[i] = 0;
            g_rumble_duration[i] = 0;
        }
        if (inserted && !g_pads[i]) {
            /* XInputClose has completed before this buffer can be reused. */
            ZeroMemory(&g_feedback[i], sizeof(g_feedback[i]));
            g_pads[i] = XInputOpen(XDEVICE_TYPE_GAMEPAD, i, XDEVICE_NO_SLOT, NULL);
        }
        if (port < 0 && g_pads[i])port = i;
    }
    /* An inserted pad in a lower port must not steal the active controller. */
    if (g_last_port >= 0 && g_pads[g_last_port])port = g_last_port;
    changed=(g_last_port!=port);
    if (changed) stopRumble();
    g_last_port=port;
    activePort=0;
    PumpRumble();
    if (port<0) return 0;
    XINPUT_STATE st;
    ZeroMemory(&st,sizeof(st));
    if (XInputGetState(g_pads[port],&st)!=ERROR_SUCCESS) {
        stopRumble();
        return 0;
    }
    activePort=port+1;
    const BYTE* a=st.Gamepad.bAnalogButtons;
    DWORD b=st.Gamepad.wButtons;
    bench::U32 bits=0;
    if (a[XINPUT_GAMEPAD_A]>30) bits|=bench::Aspect;
    if (a[XINPUT_GAMEPAD_B]>30) bits|=bench::Reset;
    if (a[XINPUT_GAMEPAD_X]>30) bits|=bench::Pattern;
    if (a[XINPUT_GAMEPAD_Y]>30) bits|=bench::Sound;
    if (b & XINPUT_GAMEPAD_START) bits|=bench::Save;
    if ((b & XINPUT_GAMEPAD_BACK) && (b & XINPUT_GAMEPAD_START)) bits|=bench::Exit;
    back=(b & XINPUT_GAMEPAD_BACK)!=0;
    if (!back) {
        if (b & XINPUT_GAMEPAD_DPAD_UP) pad|=DS_UP;
        if (b & XINPUT_GAMEPAD_DPAD_DOWN) pad|=DS_DOWN;
        if (b & XINPUT_GAMEPAD_DPAD_LEFT) pad|=DS_LEFT;
        if (b & XINPUT_GAMEPAD_DPAD_RIGHT) pad|=DS_RIGHT;
        if (!pad) {
            if (st.Gamepad.sThumbLX < -12000) pad|=DS_LEFT;
            if (st.Gamepad.sThumbLX > 12000) pad|=DS_RIGHT;
            if (st.Gamepad.sThumbLY > 12000) pad|=DS_UP;
            if (st.Gamepad.sThumbLY < -12000) pad|=DS_DOWN;
        }
        if (a[XINPUT_GAMEPAD_A]>30 || a[XINPUT_GAMEPAD_RIGHT_TRIGGER]>45) pad|=DS_C;
        if (a[XINPUT_GAMEPAD_B]>30 || a[XINPUT_GAMEPAD_LEFT_TRIGGER]>45) pad|=DS_B;
        if (a[XINPUT_GAMEPAD_X]>30) pad|=DS_A;
        if (b & XINPUT_GAMEPAD_START) pad|=DS_START;
    }
    return bits;
}
} // namespace xb
