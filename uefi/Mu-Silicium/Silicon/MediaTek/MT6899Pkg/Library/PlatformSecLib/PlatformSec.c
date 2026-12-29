/**
  Copyright (c) 2011-2012, ARM Limited. All rights reserved.
  Copyright (c) Project Silicium authors.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Library/IoLib.h>
#include <Library/PlatformSecLib.h>

#include "PlatformRegisters.h"

VOID
DisableWatchDogTimer ()
{
  // Clear enable bit with hardware key to disable watchdog
  MmioWrite32 (WDT_BASE + WDT_MODE, WDT_MODE_KEY);
}

VOID
PlatformInitialize ()
{
  // Disable Hardware WatchDog Timer to prevent early reboots
  DisableWatchDogTimer ();
}
