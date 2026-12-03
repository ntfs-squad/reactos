
typedef struct _NtfsDevice NtfsDevice, *PNtfsDevice;

#ifdef __cplusplus
extern "C" {
#endif

NTSTATUS
NtfsDiskInitializeKm(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PNtfsDevice DeviceOut);

#ifdef __cplusplus
}
#endif

