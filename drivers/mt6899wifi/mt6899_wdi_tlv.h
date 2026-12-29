#ifndef _MT6899_WDI_TLV_H_
#define _MT6899_WDI_TLV_H_

#include <ntddk.h>
#include <wdm.h>
#include <wdf.h>
#include <netadaptercx.h>
#include <wificx.h>
#include <TlvGeneratorParser.hpp>

#define MT6899_TLV_POOL_TAG 'vltW'

//
// Kernel-mode allocation operators required by WificxTLVGenParse.lib & arrayofelements.hpp
//
inline void * __cdecl operator new(_In_ size_t Size, _In_ ULONG_PTR AllocationContext) throw() {
    UNREFERENCED_PARAMETER(AllocationContext);
    if (Size == 0) Size = 1;
    return ExAllocatePool2(POOL_FLAG_NON_PAGED, Size, MT6899_TLV_POOL_TAG);
}

inline void * __cdecl operator new[](_In_ size_t Size, _In_ ULONG_PTR AllocationContext) throw() {
    UNREFERENCED_PARAMETER(AllocationContext);
    if (Size == 0) Size = 1;
    return ExAllocatePool2(POOL_FLAG_NON_PAGED, Size, MT6899_TLV_POOL_TAG);
}

void __cdecl operator delete(_In_opt_ void *Ptr) throw() {
    if (Ptr) {
        ExFreePoolWithTag(Ptr, MT6899_TLV_POOL_TAG);
    }
}

void __cdecl operator delete[](_In_opt_ void *Ptr) throw() {
    if (Ptr) {
        ExFreePoolWithTag(Ptr, MT6899_TLV_POOL_TAG);
    }
}

void __cdecl operator delete(_In_opt_ void *Ptr, _In_ size_t Size) throw() {
    UNREFERENCED_PARAMETER(Size);
    if (Ptr) {
        ExFreePoolWithTag(Ptr, MT6899_TLV_POOL_TAG);
    }
}

void __cdecl operator delete[](_In_opt_ void *Ptr, _In_ size_t Size) throw() {
    UNREFERENCED_PARAMETER(Size);
    if (Ptr) {
        ExFreePoolWithTag(Ptr, MT6899_TLV_POOL_TAG);
    }
}

//
// Construct standard 22-byte WPA2-PSK (RSNA) RSN IE for 802.11 Association Request.
// Layout: [0x30, 20, ver=1,0, group=00:0F:AC:<mcast>, pcnt=1,0, pair=00:0F:AC:<ucast>, akmcnt=1,0, akm=00:0F:AC:<akm>, rsnCap=0,0]
//
static inline UCHAR WdiCipherToOuiType(_In_ WDI_CIPHER_ALGORITHM Cipher) {
    switch (Cipher) {
    case WDI_CIPHER_ALGO_TKIP: return 2;
    case WDI_CIPHER_ALGO_CCMP: return 4;
    case WDI_CIPHER_ALGO_GCMP: return 8;
    case WDI_CIPHER_ALGO_GCMP_256: return 9;
    case WDI_CIPHER_ALGO_CCMP_256: return 10;
    default: return 4; // CCMP-128
    }
}

static inline ULONG BuildWpa2RsnIe(
    _Out_writes_bytes_(22) UCHAR OutIe[22],
    _In_ WDI_CIPHER_ALGORITHM GroupCipher,
    _In_ WDI_CIPHER_ALGORITHM PairwiseCipher,
    _In_ WDI_AUTH_ALGORITHM AuthAlgo
) {
    UCHAR akmType = (AuthAlgo == WDI_AUTH_ALGO_RSNA) ? 1 : 2; // 1 = 802.1X, 2 = PSK
    OutIe[0]  = 0x30; // Element ID: RSN
    OutIe[1]  = 20;   // Length
    OutIe[2]  = 0x01; OutIe[3]  = 0x00; // Version 1
    OutIe[4]  = 0x00; OutIe[5]  = 0x0F; OutIe[6]  = 0xAC; OutIe[7]  = WdiCipherToOuiType(GroupCipher);
    OutIe[8]  = 0x01; OutIe[9]  = 0x00; // Pairwise suite count = 1
    OutIe[10] = 0x00; OutIe[11] = 0x0F; OutIe[12] = 0xAC; OutIe[13] = WdiCipherToOuiType(PairwiseCipher);
    OutIe[14] = 0x01; OutIe[15] = 0x00; // AKM suite count = 1
    OutIe[16] = 0x00; OutIe[17] = 0x0F; OutIe[18] = 0xAC; OutIe[19] = akmType;
    OutIe[20] = 0x00; OutIe[21] = 0x00; // RSN Capabilities
    return 22;
}

#endif // _MT6899_WDI_TLV_H_
