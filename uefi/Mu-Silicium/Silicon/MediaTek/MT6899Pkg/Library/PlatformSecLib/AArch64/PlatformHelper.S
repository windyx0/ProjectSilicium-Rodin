//
// Copyright (c) 2012-2013, ARM Limited. All rights reserved.
// Copyright (c) Project Silicium authors.
// SPDX-License-Identifier: BSD-2-Clause-Patent
//

#include <AsmMacroLib.h>

ASM_FUNC (PlatformAssemblyInitialize)
  // Little Kernel on MediaTek drops to EL1 or maintains correct EL state.
  ret
