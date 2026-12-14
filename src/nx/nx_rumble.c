/* Switch: controller rumble straight through libnx HID vibration. SDL's rumble on the Switch did not reach the
 * Joy-Con or Pro Controller, so scePadSetVibration did nothing. Player 1 also drives the handheld Joy-Con. */
#include <switch.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include "nx_rumble.h"

#define STYLES 5
static const u32 style_tags[STYLES] = {HidNpadStyleTag_NpadFullKey, HidNpadStyleTag_NpadHandheld,
                                       HidNpadStyleTag_NpadJoyDual, HidNpadStyleTag_NpadJoyLeft,
                                       HidNpadStyleTag_NpadJoyRight};
typedef struct {
    HidVibrationDeviceHandle handles[2];
    int count; /* 0: not tried yet, -1: failed */
} Devices;
static Devices devices[9][STYLES];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int logged;

static void send(HidNpadIdType id, float low, float high) {
    const u32 style = hidGetNpadStyleSet(id);
    const int index = id == HidNpadIdType_Handheld ? 8 : (int)id;
    for (int s = 0; s < STYLES; ++s) {
        if (!(style & style_tags[s])) continue;
        Devices *d = &devices[index][s];
        if (d->count == 0) {
            const int n = (style_tags[s] == HidNpadStyleTag_NpadJoyLeft || style_tags[s] == HidNpadStyleTag_NpadJoyRight) ? 1 : 2;
            d->count = R_SUCCEEDED(hidInitializeVibrationDevices(d->handles, n, id, (HidNpadStyleTag)style_tags[s])) ? n : -1;
        }
        if (d->count <= 0) continue;
        HidVibrationValue v[2];
        for (int k = 0; k < 2; ++k) {
            v[k].amp_low = low;
            v[k].freq_low = 160.0f;
            v[k].amp_high = high;
            v[k].freq_high = 320.0f;
        }
        const Result rc = hidSendVibrationValues(d->handles, v, d->count);
        if (logged < 4 && (low > 0 || high > 0)) {
            ++logged;
            printf("Rumble: player %d style %#x low %.2f high %.2f rc=%#x\n", index + 1, style_tags[s], low, high, rc);
        }
        return;
    }
}

void nx_rumble(int player, unsigned char large, unsigned char small) {
    if (player < 0 || player > 7) return;
    /* The PS4's large motor is the low rumble, the small one the high buzz. */
    const float low = large / 255.0f, high = small / 255.0f;
    pthread_mutex_lock(&lock);
    send((HidNpadIdType)player, low, high);
    if (player == 0) send(HidNpadIdType_Handheld, low, high);
    pthread_mutex_unlock(&lock);
}
