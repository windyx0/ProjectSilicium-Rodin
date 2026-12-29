/* Minimal Windows Panthor DRM compatibility header (xf86drm.h) for Mesa PanVK */
#ifndef _WIN_COMPAT_XF86DRM_H_
#define _WIN_COMPAT_XF86DRM_H_

#include <stdint.h>
#include <stddef.h>
#include <errno.h>

#ifndef _WIN_COMPAT_NO_DRM_UAPI
#include "drm-uapi/drm.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

#ifndef ETIME
#define ETIME 137
#endif

#ifndef ETIMEDOUT
#define ETIMEDOUT 138
#endif

#define DRM_NODE_PRIMARY 0
#define DRM_NODE_CONTROL 1
#define DRM_NODE_RENDER  2
#define DRM_NODE_MAX     3

#define DRM_BUS_PCI       0
#define DRM_BUS_USB       1
#define DRM_BUS_PLATFORM  2
#define DRM_BUS_HOST1X    3

#ifndef DRM_CLOEXEC
#define DRM_CLOEXEC 0
#endif
#ifndef DRM_RDWR
#define DRM_RDWR    2
#endif

#define DRM_DEVICE_GET_PCI_REVISION (1 << 0)

#define DRM_CAP_SYNCOBJ          0x13
#define DRM_CAP_SYNCOBJ_TIMELINE 0x14

#ifndef DRM_SYNCOBJ_CREATE_SIGNALED
#define DRM_SYNCOBJ_CREATE_SIGNALED (1 << 0)
#endif

#ifndef DRM_SYNCOBJ_WAIT_FLAGS_WAIT_ALL
#define DRM_SYNCOBJ_WAIT_FLAGS_WAIT_ALL         (1 << 0)
#define DRM_SYNCOBJ_WAIT_FLAGS_WAIT_FOR_SUBMIT  (1 << 1)
#define DRM_SYNCOBJ_WAIT_FLAGS_WAIT_AVAILABLE   (1 << 2)
#endif

#ifndef DRM_SYNCOBJ_QUERY_FLAGS_LAST_SUBMITTED
#define DRM_SYNCOBJ_QUERY_FLAGS_LAST_SUBMITTED (1 << 0)
#endif

#define DRM_PLATFORM_DEVICE_NAME_LEN 512
#define DRM_HOST1X_DEVICE_NAME_LEN   512

typedef unsigned int drm_magic_t;

typedef struct _drmPciDeviceInfo {
   uint16_t vendor_id;
   uint16_t device_id;
   uint16_t subvendor_id;
   uint16_t subdevice_id;
   uint8_t revision_id;
} drmPciDeviceInfo, *drmPciDeviceInfoPtr;

typedef struct _drmPlatformBusInfo {
   char fullname[DRM_PLATFORM_DEVICE_NAME_LEN];
} drmPlatformBusInfo, *drmPlatformBusInfoPtr;

typedef struct _drmPlatformDeviceInfo {
   char **compatible;
} drmPlatformDeviceInfo, *drmPlatformDeviceInfoPtr;

typedef struct _drmHost1xBusInfo {
   char fullname[DRM_HOST1X_DEVICE_NAME_LEN];
} drmHost1xBusInfo, *drmHost1xBusInfoPtr;

typedef struct _drmPciBusInfo {
   uint16_t domain;
   uint8_t bus;
   uint8_t dev;
   uint8_t func;
} drmPciBusInfo, *drmPciBusInfoPtr;

typedef struct _drmDevice {
   char **nodes;
   int available_nodes;
   int bustype;
   union {
      drmPciBusInfoPtr pci;
      drmPlatformBusInfoPtr platform;
      drmHost1xBusInfoPtr host1x;
   } businfo;
   union {
      drmPciDeviceInfoPtr pci;
      drmPlatformDeviceInfoPtr platform;
   } deviceinfo;
} drmDevice, *drmDevicePtr;

typedef struct _drmVersion {
   int version_major;
   int version_minor;
   int version_patchlevel;
   int name_len;
   char *name;
   int date_len;
   char *date;
   int desc_len;
   char *desc;
} drmVersion, *drmVersionPtr;

int drmGetDevices2(uint32_t flags, drmDevicePtr devices[], int max_devices);
void drmFreeDevices(drmDevicePtr devices[], int count);
int drmGetDevice2(int fd, uint32_t flags, drmDevicePtr *device);
void drmFreeDevice(drmDevicePtr *device);
int drmGetDeviceFromDevId(uint64_t dev_id, uint32_t flags, drmDevicePtr *device);

drmVersionPtr drmGetVersion(int fd);
void drmFreeVersion(drmVersionPtr v);

char *drmGetDeviceNameFromFd2(int fd);
char *drmGetRenderDeviceNameFromFd(int fd);
int drmGetNodeTypeFromFd(int fd);
int drmGetMagic(int fd, drm_magic_t *magic);

int drmIoctl(int fd, unsigned long request, void *arg);
int drmGetCap(int fd, uint64_t capability, uint64_t *value);
int drmCloseBufferHandle(int fd, uint32_t handle);
int drmPrimeHandleToFD(int fd, uint32_t handle, uint32_t flags, int *prime_fd);
int drmPrimeFDToHandle(int fd, int prime_fd, uint32_t *handle);

int drmSyncobjCreate(int fd, uint32_t flags, uint32_t *handle);
int drmSyncobjDestroy(int fd, uint32_t handle);
int drmSyncobjHandleToFD(int fd, uint32_t handle, int *obj_fd);
int drmSyncobjFDToHandle(int fd, int obj_fd, uint32_t *handle);
int drmSyncobjImportSyncFile(int fd, uint32_t handle, int sync_file_fd);
int drmSyncobjExportSyncFile(int fd, uint32_t handle, int *sync_file_fd);
int drmSyncobjWait(int fd, uint32_t *handles, unsigned num_handles,
                   int64_t timeout_nsec, unsigned flags,
                   uint32_t *first_signaled);
int drmSyncobjReset(int fd, const uint32_t *handles, uint32_t handle_count);
int drmSyncobjSignal(int fd, const uint32_t *handles, uint32_t handle_count);
int drmSyncobjTimelineSignal(int fd, const uint32_t *handles,
                             uint64_t *points, uint32_t handle_count);
int drmSyncobjTimelineWait(int fd, uint32_t *handles, uint64_t *points,
                           unsigned num_handles, int64_t timeout_nsec,
                           unsigned flags, uint32_t *first_signaled);
int drmSyncobjQuery(int fd, uint32_t *handles, uint64_t *points,
                    uint32_t handle_count);
int drmSyncobjQuery2(int fd, uint32_t *handles, uint64_t *points,
                     uint32_t handle_count, uint32_t flags);
int drmSyncobjTransfer(int fd, uint32_t dst_handle, uint64_t dst_point,
                       uint32_t src_handle, uint64_t src_point, uint32_t flags);

#ifdef __cplusplus
}
#endif

#endif
