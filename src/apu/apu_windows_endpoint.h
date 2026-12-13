#ifndef APU_WINDOWS_ENDPOINT_H
#define APU_WINDOWS_ENDPOINT_H

/* With COM initialized, return the default console endpoint's ID (free it
 * with CoTaskMemFree) and the speaker mask of its shared-mode mix format. */
HRESULT xa2_default_endpoint(LPWSTR *id, DWORD *mask);

#endif
