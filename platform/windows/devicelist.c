/* The output devices, as the original's audio drivers list them
 * (devicelist.h). */
#define COBJMACROS
#include "devicelist.h"

#include <string.h>

const GUID oo_win_clsid_enumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
const GUID oo_win_iid_enumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
static const PROPERTYKEY key_friendly_name = {
    {0xA45C254E, 0xDF1C, 0x4EFD, {0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0}}, 14};

const WCHAR *const oo_win_default_device[2] = {L"Default output device", L"Default output device"};

int oo_win_device_name(IMMDevice *device, WCHAR *name, int n)
{
    IPropertyStore *props;
    PROPVARIANT v;
    int ok = 0;
    if (FAILED(IMMDevice_OpenPropertyStore(device, STGM_READ, &props))) return 0;
    PropVariantInit(&v);
    if (SUCCEEDED(IPropertyStore_GetValue(props, &key_friendly_name, &v)) && v.vt == VT_LPWSTR && v.pwszVal) {
        lstrcpynW(name, v.pwszVal, n);
        ok = 1;
    }
    PropVariantClear(&v);
    IPropertyStore_Release(props);
    return ok;
}

/* The active output devices after the default, at most 10 in all, as the
 * engine's list has room for. */
static DWORD WINAPI list_thread(void *arg)
{
    oo_device_list *const list = (oo_device_list *)arg;
    IMMDeviceEnumerator *e;
    IMMDeviceCollection *all;
    UINT n, i;
    HRESULT co = CoInitializeEx(NULL, COINIT_MULTITHREADED);

    if (SUCCEEDED(co) && SUCCEEDED(CoCreateInstance(&oo_win_clsid_enumerator, NULL, CLSCTX_ALL,
                                                    &oo_win_iid_enumerator, (void **)&e))) {
        if (SUCCEEDED(IMMDeviceEnumerator_EnumAudioEndpoints(e, eRender, DEVICE_STATE_ACTIVE, &all))) {
            if (SUCCEEDED(IMMDeviceCollection_GetCount(all, &n)))
                for (i = 0; i < n && list->count < 10; ++i) {
                    IMMDevice *d;
                    if (FAILED(IMMDeviceCollection_Item(all, i, &d))) continue;
                    if (oo_win_device_name(d, (WCHAR *)list->names[list->count], OO_WIN_NAME_CHARS))
                        list->caps[list->count++] = 3;
                    IMMDevice_Release(d);
                }
            IMMDeviceCollection_Release(all);
        }
        IMMDeviceEnumerator_Release(e);
    }
    if (SUCCEEDED(co)) CoUninitialize();
    return 0;
}

void oo_win_device_list(int kind, oo_device_list *list)
{
    HANDLE t;
    memset(list, 0, sizeof *list);
    lstrcpynW((WCHAR *)list->names[0], oo_win_default_device[kind ? 1 : 0], OO_WIN_NAME_CHARS);
    list->caps[0] = 3;
    list->count = 1;
    t = CreateThread(NULL, 0, list_thread, list, 0, NULL);
    if (t) {
        WaitForSingleObject(t, INFINITE);
        CloseHandle(t);
    }
}
