/* Read the real shared-mode format before opening a multichannel XAudio2 voice. */
#define COBJMACROS
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include "apu_windows_endpoint.h"

/* The SDK's C interfaces declare these UUIDs. Keep them local so the runtime
 * also links with Windows SDKs whose uuid library lacks the audio interfaces. */
static const GUID enumerator_class = { 0xbcde0395, 0xe52f, 0x467c,
    { 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e } };
static const GUID enumerator_interface = { 0xa95664d2, 0x9614, 0x4f35,
    { 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6 } };
static const GUID audio_client_interface = { 0x1cb9ad4c, 0xdbfa, 0x4c32,
    { 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2 } };

HRESULT xa2_default_endpoint(LPWSTR *id, DWORD *mask)
{
    IMMDeviceEnumerator *enumerator = NULL;
    IMMDevice *device = NULL;
    IAudioClient *client = NULL;
    WAVEFORMATEX *format = NULL;
    *id = NULL;
    *mask = 0;

    HRESULT hr = CoCreateInstance(&enumerator_class, NULL, CLSCTX_ALL,
                                  &enumerator_interface, (void **)&enumerator);
    if (SUCCEEDED(hr))
        hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(enumerator, eRender, eConsole, &device);
    if (SUCCEEDED(hr))
        hr = IMMDevice_Activate(device, &audio_client_interface, CLSCTX_ALL, NULL, (void **)&client);
    if (SUCCEEDED(hr))
        hr = IAudioClient_GetMixFormat(client, &format);
    if (SUCCEEDED(hr)) {
        if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE && format->cbSize >= 22)
            *mask = ((const WAVEFORMATEXTENSIBLE *)format)->dwChannelMask;
        hr = IMMDevice_GetId(device, id);
    }

    CoTaskMemFree(format);
    if (client) IAudioClient_Release(client);
    if (device) IMMDevice_Release(device);
    if (enumerator) IMMDeviceEnumerator_Release(enumerator);
    return hr;
}
