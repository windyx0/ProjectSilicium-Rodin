/** @file
  MediaTek MT6899 USB Platform DXE Driver.
  Initializes MT6375 OTG 5V Boost via MT6989 v2 I2C5, configures USB2 XS-PHY
  and SSUSB IPPC for Host Mode, and registers Non-Discoverable xHCI.

  Copyright (c) Project Silicium authors.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/NonDiscoverableDeviceRegistrationLib.h>
#include <Protocol/NonDiscoverableDevice.h>
#include <Protocol/UsbIo.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/SimplePointer.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/EventGroup.h>
#include <Guid/ConsoleInDevice.h>

#define MT6899_XHCI_BASE           0x11200000ULL
#define MT6899_XHCI_SIZE           0x10000ULL
#define MT6899_SSUSB_MAC_BASE      0x11201000ULL
#define MT6899_SSUSB_U2_MAC_MISC   (MT6899_SSUSB_MAC_BASE + 0x0C84)
#define MT6899_IPPC_BASE           0x11203E00ULL

//
// Verified SSUSB IPPC register offsets (from MT6899 mtu3.ko)
//
#define IPPC_SSUSB_IP_PW_CTRL0     (MT6899_IPPC_BASE + 0x0000)
#define IPPC_SSUSB_IP_PW_CTRL1     (MT6899_IPPC_BASE + 0x0004)
#define IPPC_SSUSB_IP_PW_CTRL2     (MT6899_IPPC_BASE + 0x0008)
#define IPPC_SSUSB_IP_PW_STS1      (MT6899_IPPC_BASE + 0x0010)
#define IPPC_SSUSB_IP_PW_STS2      (MT6899_IPPC_BASE + 0x0014)
#define IPPC_SSUSB_U3_CTRL_0P      (MT6899_IPPC_BASE + 0x0030)
#define IPPC_SSUSB_U2_CTRL_0P      (MT6899_IPPC_BASE + 0x0050)
#define IPPC_SSUSB_U2_CTRL_1P      (MT6899_IPPC_BASE + 0x0080)
#define IPPC_SSUSB_PORT_CTRL       (MT6899_IPPC_BASE + 0x009C)

//
// USB 2.0 XS-PHY Common Bank (0x11C90000 + 0x300, from phy-mtk-xsphy.ko)
//
#define MT6899_U2PHY_COM_BASE      0x11C90300ULL
#define XSP_USBPHYACR0             (MT6899_U2PHY_COM_BASE + 0x0000)
#define XSP_USBPHYACR6             (MT6899_U2PHY_COM_BASE + 0x0018)
#define XSP_U2PHYACR4              (MT6899_U2PHY_COM_BASE + 0x0020)
#define XSP_U2PHYDTM0              (MT6899_U2PHY_COM_BASE + 0x0068)
#define XSP_U2PHYDTM1              (MT6899_U2PHY_COM_BASE + 0x006C)

//
// MT6899 imp_iic_wrap_n clock gate & MT6989/MT6899 I2C5 Controller (mt_i2c_regs_v2)
//
#define MT6899_IMP_IIC_WRAP_N_BASE 0x11F02000ULL
#define IMPN_CG_CLR                (MT6899_IMP_IIC_WRAP_N_BASE + 0x0E04)
#define IMPN_CG_STA                (MT6899_IMP_IIC_WRAP_N_BASE + 0x0E08)

#define MT6899_I2C5_BASE           0x11F01000ULL
#define I2C_OFFSET_DATA_PORT       0x00
#define I2C_OFFSET_INTR_MASK       0x08
#define I2C_OFFSET_INTR_STAT       0x0C
#define I2C_OFFSET_CONTROL         0x10
#define I2C_OFFSET_TRANSFER_LEN    0x14
#define I2C_OFFSET_TRANSAC_LEN     0x18
#define I2C_OFFSET_TIMING          0x20
#define I2C_OFFSET_START           0x24
#define I2C_OFFSET_FIFO_CLR        0x38
#define I2C_OFFSET_TRANSFER_LEN_AUX 0x44
#define I2C_OFFSET_SLAVE_ADDR      0x94

#define MT6375_SLAVE_CHG_7BIT      0x34
#define MT6375_SLAVE_TCPC_7BIT     0x4E

STATIC
BOOLEAN
Mt6899I2cWaitComplete (
  VOID
  )
{
  UINT16 Stat;
  UINT32 Timeout;

  for (Timeout = 0; Timeout < 20000; Timeout++) {
    Stat = MmioRead16 (MT6899_I2C5_BASE + I2C_OFFSET_INTR_STAT);
    if ((Stat & 0x06U) != 0) {
      MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_INTR_STAT, Stat);
      MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_FIFO_CLR, 0x3);
      return FALSE;
    }
    if ((Stat & 1U) != 0) {
      MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_INTR_STAT, Stat);
      return TRUE;
    }
    gBS->Stall (1);
  }

  Stat = MmioRead16 (MT6899_I2C5_BASE + I2C_OFFSET_INTR_STAT);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_INTR_STAT, Stat);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_FIFO_CLR, 0x3);
  return FALSE;
}

STATIC
BOOLEAN
Mt6899I2cWriteReg8 (
  IN UINT8 Slave7Bit,
  IN UINT8 Reg,
  IN UINT8 Val
  )
{
  UINT16 Ctrl;

  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_FIFO_CLR, 0x3);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_INTR_MASK, 0);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_INTR_STAT, 0x20F);

  Ctrl = (UINT16)((MmioRead16 (MT6899_I2C5_BASE + I2C_OFFSET_CONTROL) & (UINT16)(~0x31FU)) | 0x20U);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_CONTROL, Ctrl);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_SLAVE_ADDR, (UINT16)(Slave7Bit << 1));
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_TRANSAC_LEN, 1);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_TRANSFER_LEN, 2);

  MmioWrite8 (MT6899_I2C5_BASE + I2C_OFFSET_DATA_PORT, Reg);
  MmioWrite8 (MT6899_I2C5_BASE + I2C_OFFSET_DATA_PORT, Val);

  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_START, 1);

  return Mt6899I2cWaitComplete ();
}

STATIC
BOOLEAN
Mt6899I2cReadReg8 (
  IN  UINT8 Slave7Bit,
  IN  UINT8 Reg,
  OUT UINT8 *Val
  )
{
  UINT16 Ctrl;

  if (Val == NULL) {
    return FALSE;
  }

  //
  // Single-transaction MT6989 v2 WRRD Repeated-Start read
  //
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_FIFO_CLR, 0x3);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_INTR_MASK, 0);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_INTR_STAT, 0x20F);

  Ctrl = (UINT16)((MmioRead16 (MT6899_I2C5_BASE + I2C_OFFSET_CONTROL) & (UINT16)(~0x31FU)) | 0x32U);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_CONTROL, Ctrl);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_SLAVE_ADDR, (UINT16)(Slave7Bit << 1));
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_TRANSFER_LEN, 1);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_TRANSFER_LEN_AUX, 1);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_TRANSAC_LEN, 2);

  MmioWrite8 (MT6899_I2C5_BASE + I2C_OFFSET_DATA_PORT, Reg);
  MmioWrite16 (MT6899_I2C5_BASE + I2C_OFFSET_START, 1);

  if (!Mt6899I2cWaitComplete ()) {
    return FALSE;
  }

  *Val = MmioRead8 (MT6899_I2C5_BASE + I2C_OFFSET_DATA_PORT);
  return TRUE;
}

STATIC
BOOLEAN
Mt6899I2cUpdateBits (
  IN UINT8 Slave7Bit,
  IN UINT8 Reg,
  IN UINT8 Mask,
  IN UINT8 Val
  )
{
  UINT8 Cur;

  if (!Mt6899I2cReadReg8 (Slave7Bit, Reg, &Cur)) {
    return FALSE;
  }

  Cur = (UINT8)((Cur & (UINT8)(~Mask)) | (Val & Mask));
  return Mt6899I2cWriteReg8 (Slave7Bit, Reg, Cur);
}

STATIC
VOID
Mt6375EnableOtg5VBoost (
  VOID
  )
{
  UINT32  CgSta;
  UINT16  Timing;
  UINT8   DevId      = 0;
  UINT8   Reg20      = 0;
  UINT8   Reg20After = 0;
  UINT8   Reg30      = 0;
  UINT8   Reg31      = 0;
  UINT8   Reg32      = 0;
  BOOLEAN Ok;

  DEBUG ((EFI_D_ERROR, "[USB] Step 1: Un-gating imp_iic_wrap_n (0x11F02E04)...\n"));
  MmioWrite32 (IMPN_CG_CLR, 0x0000000FU);
  CgSta  = MmioRead32 (IMPN_CG_STA);
  Timing = MmioRead16 (MT6899_I2C5_BASE + I2C_OFFSET_TIMING);
  DEBUG ((EFI_D_ERROR, "[USB] impn_cg_sta=0x%08x I2C5 TIMING=0x%04x\n", CgSta, Timing));
  if (Timing == 0) {
    DEBUG ((EFI_D_ERROR, "[USB] WARNING: I2C5 TIMING is 0, skipping MT6375 I2C access\n"));
    return;
  }

  Ok = Mt6899I2cReadReg8 (MT6375_SLAVE_CHG_7BIT, 0x00, &DevId);
  DEBUG ((EFI_D_ERROR, "[USB] Step 2: MT6375 DevID=0x%02x (I2C %a)\n", DevId, Ok ? "OK" : "FAIL"));
  if (!Ok || (DevId & 0xF0U) != 0x70U) {
    DEBUG ((EFI_D_ERROR, "[USB] MT6375 DevID check failed, aborting OTG Boost writes\n"));
    return;
  }

  Ok = Mt6899I2cReadReg8 (MT6375_SLAVE_CHG_7BIT, 0x20, &Reg20);
  DEBUG ((EFI_D_ERROR, "[USB] MT6375 Reg20_before=0x%02x (I2C %a)\n", Reg20, Ok ? "OK" : "FAIL"));
  if (!Ok || Reg20 == 0x00U || Reg20 == 0xFFU) {
    DEBUG ((EFI_D_ERROR, "[USB] MT6375 Reg20 sanity check failed, aborting writes to protect power path\n"));
    return;
  }

  {
    UINT8 Tcpc1A = 0, Pwr9F = 0;
    Mt6899I2cReadReg8 (MT6375_SLAVE_TCPC_7BIT, 0x1A, &Tcpc1A);
    Mt6899I2cReadReg8 (MT6375_SLAVE_TCPC_7BIT, 0x9F, &Pwr9F);
    if (((Reg20 & 0x04U) != 0) && (Tcpc1A == 0x25U) && ((Pwr9F & 0x20U) != 0)) {
      DEBUG ((EFI_D_ERROR, "[USB] OTG 5V & TCPC DFP already active (R20=%02x 1A=%02x 9F=%02x)\n", Reg20, Tcpc1A, Pwr9F));
      return;
    }
  }

  // Clear battery-backed BC1.2/DPDM clamps & latched OTG faults left by raw PMIC writes
  {
    UINT8 R53 = 0, R54 = 0, R56 = 0, R34 = 0;
    Mt6899I2cReadReg8 (MT6375_SLAVE_CHG_7BIT, 0x53, &R53);
    Mt6899I2cReadReg8 (MT6375_SLAVE_CHG_7BIT, 0x54, &R54);
    Mt6899I2cReadReg8 (MT6375_SLAVE_CHG_7BIT, 0x56, &R56);
    Mt6899I2cReadReg8 (MT6375_SLAVE_CHG_7BIT, 0x34, &R34);
    DEBUG ((EFI_D_ERROR, "[USB] MT6375 pre: R53=%02x R54=%02x R56=%02x R34=%02x\n", R53, R54, R56, R34));
  }

  Mt6899I2cWriteReg8  (MT6375_SLAVE_CHG_7BIT, 0x53, 0x00);
  Mt6899I2cWriteReg8  (MT6375_SLAVE_CHG_7BIT, 0x54, 0x00);
  Mt6899I2cWriteReg8  (MT6375_SLAVE_CHG_7BIT, 0x56, 0x00);
  Mt6899I2cWriteReg8  (MT6375_SLAVE_CHG_7BIT, 0x57, 0x00);
  Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x50, 0x80, 0x00);
  Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x3B, 0x40, 0x00);
  Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x2A, 0x08, 0x00);
  Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x20, 0x4C, 0x00);
  gBS->Stall (15000);

  // Reset & configure MT6375 TCPC (0x4E) cleanly into Host/DFP mode (Rp 3.0A on CC1 & CC2)
  {
    UINT8 TcpcVidL = 0, TcpcRole = 0, TcpcPwr = 0, TcpcCc = 0, Tcpc9F = 0;
    if (Mt6899I2cReadReg8 (MT6375_SLAVE_TCPC_7BIT, 0x00, &TcpcVidL)) {
      Mt6899I2cWriteReg8  (MT6375_SLAVE_TCPC_7BIT, 0xB0, 0x01);
      gBS->Stall (25000);
      Mt6899I2cUpdateBits (MT6375_SLAVE_TCPC_7BIT, 0x1C, 0x14, 0x00);
      Mt6899I2cWriteReg8  (MT6375_SLAVE_TCPC_7BIT, 0x1A, 0x25);
      gBS->Stall (10000);
      Mt6899I2cReadReg8   (MT6375_SLAVE_TCPC_7BIT, 0x1A, &TcpcRole);
      Mt6899I2cReadReg8   (MT6375_SLAVE_TCPC_7BIT, 0x1C, &TcpcPwr);
      Mt6899I2cReadReg8   (MT6375_SLAVE_TCPC_7BIT, 0x1D, &TcpcCc);
      Mt6899I2cReadReg8   (MT6375_SLAVE_TCPC_7BIT, 0x9F, &Tcpc9F);
      DEBUG ((EFI_D_ERROR, "[USB] TCPC 0x4E: VIDL=%02x 1A=%02x 1C=%02x CC=%02x 9F=%02x\n",
        TcpcVidL, TcpcRole, TcpcPwr, TcpcCc, Tcpc9F));
    }
  }

  // 1. Unlock MT6375 hidden mode (Reg 0x07 = 0x69 -> bank reg 0x107)
  Mt6899I2cWriteReg8 (MT6375_SLAVE_CHG_7BIT, 0x07, 0x69);

  // 2. Apply Boost parameters for OTG mode (mt6375_set_boost_param en=1)
  Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x21, 0xC0, 0x00);
  Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x35, 0x03, 0x03);
  Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x40, 0xC0, 0xC0);
  Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x29, 0x80, 0x00);

  // 3. Lock MT6375 hidden mode (Reg 0x07 = 0x00)
  Mt6899I2cWriteReg8 (MT6375_SLAVE_CHG_7BIT, 0x07, 0x00);

  // 4. Set OTG LBP=2.8V (0x30[3:0]=0x01), VBUS=5.15V (0x31[5:0]=0x0C), Current Limit=2400mA (0x32[2:0]=0x06)
  Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x30, 0x0F, 0x01);
  Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x31, 0x3F, 0x0C);
  Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x32, 0x07, 0x06);

  // 5. Enable OTG Boost converter (Reg 0x20 bit 2 = 1, read-modify-write)
  Ok = Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x20, 0x04, 0x04);
  if (Ok) {
    Mt6899I2cReadReg8 (MT6375_SLAVE_CHG_7BIT, 0x20, &Reg20After);
    Mt6899I2cReadReg8 (MT6375_SLAVE_CHG_7BIT, 0x30, &Reg30);
    Mt6899I2cReadReg8 (MT6375_SLAVE_CHG_7BIT, 0x31, &Reg31);
    Mt6899I2cReadReg8 (MT6375_SLAVE_CHG_7BIT, 0x32, &Reg32);
  }

  DEBUG ((EFI_D_ERROR, "[USB] MT6375 OTG 5V Boost=%a R20=%02x R30=%02x R31=%02x R32=%02x\n",
    Ok ? "OK" : "FAIL", Reg20After, Reg30, Reg31, Reg32));
}

STATIC
VOID
Mt6899Usb2PhyHostInit (
  VOID
  )
{
  UINT32 Val;

  DEBUG ((EFI_D_ERROR, "[USB] Step 3: Configuring USB 2.0 XS-PHY (0x11C90300)...\n"));

  // Disable BC1.1 switch (BIT23) and enable OTG VBUS comparator (BIT20)
  Val = MmioRead32 (XSP_USBPHYACR6);
  Val &= ~(1U << 23);
  Val |= (1U << 20);
  MmioWrite32 (XSP_USBPHYACR6, Val);

  // Enable USB2 PHY BGR/PLL reference bit (BIT5)
  Val = MmioRead32 (XSP_USBPHYACR0);
  Val |= (1U << 5);
  MmioWrite32 (XSP_USBPHYACR0, Val);

  // Clear DP/DM 100K pull-up/down on U2PHYACR4
  Val = MmioRead32 (XSP_U2PHYACR4);
  Val &= ~0x00000300U;
  MmioWrite32 (XSP_U2PHYACR4, Val);

  // Clear UART/force-suspendm/force-opmode overrides on XSP_U2PHYDTM0
  Val = MmioRead32 (XSP_U2PHYDTM0);
  Val &= ~((1U << 26) | (1U << 18) | 0xC0U);
  MmioWrite32 (XSP_U2PHYDTM0, Val);

  // Disable UART, force Host IDDIG=0, assert VBUSVALID/AVALID on XSP_U2PHYDTM1
  Val = MmioRead32 (XSP_U2PHYDTM1);
  Val &= ~((1U << 16) | (1U << 1));
  Val |= (1U << 9) | (1U << 5) | (1U << 2);
  MmioWrite32 (XSP_U2PHYDTM1, Val);
}

STATIC EFI_HANDLE mXhciHandle = NULL;
STATIC EFI_EVENT  mOtgWatchdogEvent = NULL;
STATIC EFI_EVENT  mUsbExitBootServicesEvent = NULL;
STATIC BOOLEAN    mInWatchdog = FALSE;
STATIC UINTN      mWatchdogTicks = 0;

STATIC
VOID
AutoBindHotpluggedUsbDevices (
  VOID
  )
{
  EFI_STATUS                    Status;
  UINTN                         Count;
  EFI_HANDLE                    *Handles;
  UINTN                         Index;
  EFI_USB_IO_PROTOCOL           *UsbIo;
  EFI_USB_INTERFACE_DESCRIPTOR  IfDesc;
  EFI_BLOCK_IO_PROTOCOL         *BlkIo;
  UINTN                         FsCount;
  EFI_HANDLE                    *FsHandles;

  //
  // 1. Bind any newly hotplugged USB Mass Storage or HID Keyboard interfaces
  //
  Count   = 0;
  Handles = NULL;
  Status  = gBS->LocateHandleBuffer (ByProtocol, &gEfiUsbIoProtocolGuid, NULL, &Count, &Handles);
  if (!EFI_ERROR (Status) && (Handles != NULL)) {
    for (Index = 0; Index < Count; Index++) {
      Status = gBS->HandleProtocol (Handles[Index], &gEfiUsbIoProtocolGuid, (VOID **)&UsbIo);
      if (EFI_ERROR (Status) || (UsbIo == NULL)) {
        continue;
      }

      if (EFI_ERROR (UsbIo->UsbGetInterfaceDescriptor (UsbIo, &IfDesc))) {
        continue;
      }

      if ((IfDesc.InterfaceClass == 0x08) &&
          EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, (VOID **)&BlkIo)))
      {
        gBS->ConnectController (Handles[Index], NULL, NULL, TRUE);
      } else if ((IfDesc.InterfaceClass == 0x03) &&
                 (IfDesc.InterfaceProtocol == 0x01) &&
                 EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimpleTextInProtocolGuid, (VOID **)&BlkIo)))
      {
        gBS->ConnectController (Handles[Index], NULL, NULL, TRUE);
      } else if ((IfDesc.InterfaceClass == 0x03) &&
                 (IfDesc.InterfaceProtocol == 0x02) &&
                 EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiSimplePointerProtocolGuid, (VOID **)&BlkIo)))
      {
        gBS->ConnectController (Handles[Index], NULL, NULL, TRUE);
      }
    }

    FreePool (Handles);
  }

  //
  // 2. Bind hotplugged USB keyboard SimpleTextIn to ConPlatform/ConSplitter
  //
  Count   = 0;
  Handles = NULL;
  Status  = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleTextInProtocolGuid, NULL, &Count, &Handles);
  if (!EFI_ERROR (Status) && (Handles != NULL)) {
    for (Index = 0; Index < Count; Index++) {
      VOID  *Dummy = NULL;
      if (!EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiUsbIoProtocolGuid, &Dummy)) &&
          EFI_ERROR (gBS->HandleProtocol (Handles[Index], &gEfiConsoleInDeviceGuid, &Dummy)))
      {
        gBS->ConnectController (Handles[Index], NULL, NULL, TRUE);
      }
    }

    FreePool (Handles);
  }

  //
  // 3. If no filesystem is currently mounted, try connecting removable raw BlockIo handles
  //
  FsCount   = 0;
  FsHandles = NULL;
  Status    = gBS->LocateHandleBuffer (ByProtocol, &gEfiSimpleFileSystemProtocolGuid, NULL, &FsCount, &FsHandles);
  if (!EFI_ERROR (Status) && (FsHandles != NULL)) {
    FreePool (FsHandles);
  }

  if (EFI_ERROR (Status) || (FsCount == 0)) {
    Count   = 0;
    Handles = NULL;
    Status  = gBS->LocateHandleBuffer (ByProtocol, &gEfiBlockIoProtocolGuid, NULL, &Count, &Handles);
    if (!EFI_ERROR (Status) && (Handles != NULL)) {
      for (Index = 0; Index < Count; Index++) {
        Status = gBS->HandleProtocol (Handles[Index], &gEfiBlockIoProtocolGuid, (VOID **)&BlkIo);
        if (!EFI_ERROR (Status) && (BlkIo != NULL) && (BlkIo->Media != NULL) &&
            BlkIo->Media->RemovableMedia && !BlkIo->Media->LogicalPartition)
        {
          gBS->ConnectController (Handles[Index], NULL, NULL, TRUE);
        }
      }

      FreePool (Handles);
    }
  }
}

STATIC
VOID
EFIAPI
Mt6375OtgWatchdog (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  UINT8   Reg20 = 0;
  UINT8   Tcpc1A = 0;
  BOOLEAN Ok;

  if (mInWatchdog) {
    return;
  }

  mInWatchdog = TRUE;
  mWatchdogTicks++;

  if (MmioRead16 (MT6899_I2C5_BASE + I2C_OFFSET_TIMING) != 0) {
    Ok = Mt6899I2cReadReg8 (MT6375_SLAVE_CHG_7BIT, 0x20, &Reg20);
    if (Ok && (Reg20 != 0x00U) && (Reg20 != 0xFFU) && ((Reg20 & 0x04U) == 0)) {
      DEBUG ((EFI_D_ERROR, "[USB] OTG 5V dropped (Reg20=0x%02x), re-enabling...\n", Reg20));
      Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x20, 0x4C, 0x00);
      Mt6899I2cWriteReg8  (MT6375_SLAVE_TCPC_7BIT, 0x1A, 0x25);
      Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x2A, 0x08, 0x00);
      Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x30, 0x0F, 0x01);
      Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x31, 0x3F, 0x0C);
      Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x32, 0x07, 0x06);
      Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x20, 0x04, 0x04);
    }

    if (Mt6899I2cReadReg8 (MT6375_SLAVE_TCPC_7BIT, 0x1A, &Tcpc1A) && (Tcpc1A != 0x25U)) {
      Mt6899I2cWriteReg8 (MT6375_SLAVE_TCPC_7BIT, 0x1A, 0x25);
    }
  }

  if (mWatchdogTicks >= 2U) {
    AutoBindHotpluggedUsbDevices ();
  }

  mInWatchdog = FALSE;
}

STATIC
VOID
EFIAPI
OnUsbExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (mOtgWatchdogEvent != NULL) {
    gBS->SetTimer (mOtgWatchdogEvent, TimerCancel, 0);
    gBS->CloseEvent (mOtgWatchdogEvent);
    mOtgWatchdogEvent = NULL;
  }
}

STATIC
VOID
Mt6899UsbHostInit (
  VOID
  )
{
  UINT32 Val;
  UINT32 Sts1 = 0;
  UINT32 Sts2 = 0;
  UINT32 Timeout;

  DEBUG ((EFI_D_ERROR, "[USB] Initializing MT6899 SSUSB xHCI Host Controller...\n"));

  //
  // 1. Enable physical OTG 5V VBUS boost and configure USB2 XS-PHY
  //
  Mt6375EnableOtg5VBoost ();
  Mt6899Usb2PhyHostInit ();

  DEBUG ((EFI_D_ERROR, "[USB] Step 4: Configuring SSUSB IPPC (0x11203E00)...\n"));

  //
  // 2. Pulse global IPPC software reset (Bit 0 of IP_PW_CTRL0)
  //
  Val = MmioRead32 (IPPC_SSUSB_IP_PW_CTRL0);
  Val |= 1U;
  MmioWrite32 (IPPC_SSUSB_IP_PW_CTRL0, Val);
  gBS->Stall (1000);
  Val &= ~1U;
  MmioWrite32 (IPPC_SSUSB_IP_PW_CTRL0, Val);

  //
  // 3. Power up Host domain (clear SSUSB_IP_HOST_PDN bit 0)
  //
  Val = MmioRead32 (IPPC_SSUSB_IP_PW_CTRL1);
  Val &= ~1U;
  MmioWrite32 (IPPC_SSUSB_IP_PW_CTRL1, Val);

  //
  // 4. Configure USB 2.0 Port 0 Control (IPPC + 0x50) and SSUSB U2 MAC Misc (0x11201C84)
  //
  Val = MmioRead32 (IPPC_SSUSB_U2_CTRL_0P);
  Val &= ~0x1807U;
  Val |= 0x0A04U;
  MmioWrite32 (IPPC_SSUSB_U2_CTRL_0P, Val);

  MmioOr32 (MT6899_SSUSB_U2_MAC_MISC, 0x3U);

  //
  // 5. Configure USB 3.0 Port 0 Control (IPPC + 0x30) & U2 Port 1 Control (IPPC + 0x80)
  //
  Val = MmioRead32 (IPPC_SSUSB_U3_CTRL_0P);
  Val &= ~0x7U;
  Val |= (1U << 2);
  MmioWrite32 (IPPC_SSUSB_U3_CTRL_0P, Val);

  Val = MmioRead32 (IPPC_SSUSB_U2_CTRL_1P);
  Val &= ~0x7U;
  Val |= (1U << 2);
  MmioWrite32 (IPPC_SSUSB_U2_CTRL_1P, Val);

  //
  // 6. Enable port in IPPC Port Control (Offset 0x9C, Bit 3)
  //
  Val = MmioRead32 (IPPC_SSUSB_PORT_CTRL);
  Val |= (1U << 3);
  MmioWrite32 (IPPC_SSUSB_PORT_CTRL, Val);

  //
  // 7. Poll SSUSB_IP_PW_STS1 for PLL & xHCI reset stabilization (bits 0, 8, 10, 11 = 0x0D01)
  //
  for (Timeout = 0; Timeout < 500; Timeout++) {
    Sts1 = MmioRead32 (IPPC_SSUSB_IP_PW_STS1);
    if ((Sts1 & 0x0D01U) == 0x0D01U) {
      break;
    }
    gBS->Stall (100);
  }
  Sts2 = MmioRead32 (IPPC_SSUSB_IP_PW_STS2);

  //
  // 8. Wait for VBUS_9F & active PORTSC.CCS (1000 ms baseline, up to 2500 ms if CC sees attach)
  //
  {
    UINT8  Pwr9F = 0, TcpcCc = 0;
    UINT32 WaitMs = 0, MaxWaitMs = 1000;
    UINT32 P1 = 0, P2 = 0, P3 = 0;

    for (WaitMs = 0; WaitMs < 500; WaitMs += 50) {
      Mt6899I2cReadReg8 (MT6375_SLAVE_TCPC_7BIT, 0x9F, &Pwr9F);
      if ((Pwr9F & 0x20U) != 0) {
        break;
      }
      gBS->Stall (50000);
    }
    if ((Pwr9F & 0x20U) == 0) {
      DEBUG ((EFI_D_ERROR, "[USB] VBUS_9F=%02x not ready yet, re-asserting MT6375 Boost...\n", Pwr9F));
      Mt6899I2cUpdateBits (MT6375_SLAVE_CHG_7BIT, 0x20, 0x04, 0x04);
      gBS->Stall (200000);
      Mt6899I2cReadReg8 (MT6375_SLAVE_TCPC_7BIT, 0x9F, &Pwr9F);
    }

    Mt6899I2cReadReg8 (MT6375_SLAVE_TCPC_7BIT, 0x1D, &TcpcCc);
    if ((TcpcCc & 0x0FU) != 0) {
      MaxWaitMs = 2500;
    }
    for (WaitMs = 0; WaitMs < MaxWaitMs; WaitMs += 50) {
      P1 = MmioRead32 (MT6899_XHCI_BASE + 0x420);
      P2 = MmioRead32 (MT6899_XHCI_BASE + 0x430);
      P3 = MmioRead32 (MT6899_XHCI_BASE + 0x440);
      if (((P1 | P2 | P3) & 1U) != 0) {
        gBS->Stall (350000);
        break;
      }
      gBS->Stall (50000);
    }

    DEBUG ((EFI_D_ERROR, "[USB] Wait=%ums CC=%02x VBUS_9F=%02x PORTSC: P1=%08x P2=%08x P3=%08x\n",
      WaitMs, TcpcCc, Pwr9F,
      MmioRead32 (MT6899_XHCI_BASE + 0x420),
      MmioRead32 (MT6899_XHCI_BASE + 0x430),
      MmioRead32 (MT6899_XHCI_BASE + 0x440)));
  }

  DEBUG ((
    EFI_D_ERROR,
    "[USB] MT6899 SSUSB IPPC ready: STS1=0x%08x STS2=0x%08x U2_CTRL=0x%08x U3_CTRL=0x%08x\n",
    Sts1,
    Sts2,
    MmioRead32 (IPPC_SSUSB_U2_CTRL_0P),
    MmioRead32 (IPPC_SSUSB_U3_CTRL_0P)
    ));
}

STATIC
VOID
EFIAPI
OnEndOfDxe (
  IN EFI_EVENT Event,
  IN VOID     *Context
  )
{
  EFI_STATUS Status;

  Mt6899UsbHostInit ();

  if (mXhciHandle != NULL) {
    DEBUG ((EFI_D_ERROR, "[USB] OnEndOfDxe: Connecting xHCI Controller %p recursively...\n", mXhciHandle));
    Status = gBS->ConnectController (mXhciHandle, NULL, NULL, TRUE);
    DEBUG ((EFI_D_ERROR, "[USB] ConnectController returned %r\n", Status));
  }

  if (mOtgWatchdogEvent == NULL) {
    Status = gBS->CreateEvent (
                    EVT_TIMER | EVT_NOTIFY_SIGNAL,
                    TPL_CALLBACK,
                    Mt6375OtgWatchdog,
                    NULL,
                    &mOtgWatchdogEvent
                    );
    if (!EFI_ERROR (Status)) {
      gBS->SetTimer (mOtgWatchdogEvent, TimerPeriodic, 5000000ULL);
    }
  }

  if (mUsbExitBootServicesEvent == NULL) {
    gBS->CreateEventEx (
           EVT_NOTIFY_SIGNAL,
           TPL_CALLBACK,
           OnUsbExitBootServices,
           NULL,
           &gEfiEventExitBootServicesGuid,
           &mUsbExitBootServicesEvent
           );
  }

  gBS->CloseEvent (Event);
}

EFI_STATUS
EFIAPI
UsbPlatformDxeInitialize (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  EFI_STATUS Status;
  EFI_EVENT  EndOfDxeEvent;

  DEBUG ((EFI_D_ERROR, "\n[USB] UsbPlatformDxeInitialize START\n"));

  Status = RegisterNonDiscoverableMmioDevice (
             0,
             NonDiscoverableDeviceTypeXhci,
             NonDiscoverableDeviceDmaTypeNonCoherent,
             NULL,
             &mXhciHandle,
             1,
             (UINTN)MT6899_XHCI_BASE,
             (UINTN)MT6899_XHCI_SIZE
             );

  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "[USB] RegisterNonDiscoverableMmioDevice failed: %r\n", Status));
    return Status;
  }

  DEBUG ((EFI_D_ERROR, "[USB] Registered Non-Discoverable xHCI (0x%llx, 0x%llx) successfully! Handle=%p\n",
    MT6899_XHCI_BASE, MT6899_XHCI_SIZE, mXhciHandle));

  //
  // Register an event on EndOfDxe to initialize USB hardware after DXE console
  // init and before XhciDxe binds to the non-discoverable controller.
  //
  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  OnEndOfDxe,
                  NULL,
                  &gEfiEndOfDxeEventGroupGuid,
                  &EndOfDxeEvent
                  );

  return EFI_SUCCESS;
}
