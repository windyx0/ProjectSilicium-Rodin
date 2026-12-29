def make_apic(unicore=False):
    s = """[000h 0000 004h]                   Signature : "APIC"    [Multiple APIC Description Table (MADT)]
[004h 0004 004h]                Table Length : 000002E4
[008h 0008 001h]                    Revision : 05
[009h 0009 001h]                    Checksum : 00
[00Ah 0010 006h]                      Oem ID : "MTK   "
[010h 0016 008h]                Oem Table ID : "MT6899  "
[018h 0024 004h]                Oem Revision : 00006899
[01Ch 0028 004h]             Asl Compiler ID : "INTL"
[020h 0032 004h]       Asl Compiler Revision : 20260408

[024h 0036 004h]          Local Apic Address : 00000000
[028h 0040 004h]       Flags (decoded below) : 00000000
                         PC-AT Compatibility : 0
"""
    mpidrs = [0x000000, 0x000001, 0x000002, 0x000003, 0x000100, 0x000101, 0x000102, 0x000200]
    effs   = [0, 0, 0, 0, 1, 1, 1, 2]
    for i in range(8):
        en = 1 if (i == 0 or not unicore) else 0
        s += f"""
[000h 0000 001h]               Subtable Type : 0B [Generic Interrupt Controller]
[000h 0000 001h]                      Length : 52
[000h 0000 002h]                    Reserved : 0000
[000h 0000 004h]        CPU Interface Number : {i:08X}
[000h 0000 004h]               Processor UID : {i:08X}
[000h 0000 004h]       Flags (decoded below) : {en:08X}
                           Processor Enabled : {en}
          Performance Interrupt Trigger Mode : 0
          Virtual GIC Interrupt Trigger Mode : 0
[000h 0000 004h]    Parking Protocol Version : 00000000
[000h 0000 004h]       Performance Interrupt : 00000017
[000h 0000 008h]              Parked Address : 0000000000000000
[000h 0000 008h]                Base Address : 0000000000000000
[000h 0000 008h]    Virtual GIC Base Address : 0000000000000000
[000h 0000 008h] Hypervisor GIC Base Address : 0000000000000000
[000h 0000 004h]       Virtual GIC Interrupt : 00000019
[000h 0000 008h]  Redistributor Base Address : 0000000000000000
[000h 0000 008h]                   ARM MPIDR : {mpidrs[i]:016X}
[000h 0000 001h]            Efficiency Class : {effs[i]:02X}
[000h 0000 001h]                    Reserved : 00
[000h 0000 002h]      SPE Overflow Interrupt : 0000
[000h 0000 002h]              TRBE Interrupt : 0000
"""
    s += """
[000h 0000 001h]               Subtable Type : 0C [Generic Interrupt Distributor]
[000h 0000 001h]                      Length : 18
[000h 0000 002h]                    Reserved : 0000
[000h 0000 004h]       Local GIC Hardware ID : 00000000
[000h 0000 008h]                Base Address : 000000000C400000
[000h 0000 004h]              Interrupt Base : 00000000
[000h 0000 001h]                     Version : 03
[000h 0000 003h]                    Reserved : 000000

[000h 0000 001h]               Subtable Type : 0E [Generic Interrupt Redistributor]
[000h 0000 001h]                      Length : 10
[000h 0000 002h]                    Reserved : 0000
[000h 0000 008h]                Base Address : 000000000C440000
[000h 0000 004h]                      Length : 00200000
"""
    return s

import os, subprocess

paths = [
    'D:/Downloads/ProjectSilicium/Silicium-ACPI/Silicon/MediaTek/MT6899',
    'D:/Downloads/ProjectSilicium/Mu-Silicium/Silicium-ACPI/Silicon/MediaTek/MT6899'
]

iasl = 'D:/Downloads/ProjectSilicium/tools/iasl.exe'

for p in paths:
    decompiled = os.path.join(p, 'Decompiled')
    os.makedirs(decompiled, exist_ok=True)
    apic_dsl = os.path.join(decompiled, 'APIC.dsl')
    unicore_dsl = os.path.join(decompiled, 'APIC.UniCore.dsl')
    with open(apic_dsl, 'w') as f:
        f.write(make_apic(unicore=False))
    with open(unicore_dsl, 'w') as f:
        f.write(make_apic(unicore=True))
    
    # Compile with iasl
    cmd1 = f'"{iasl}" -tc "{apic_dsl}"'
    subprocess.run(cmd1, shell=True, check=True, cwd=p)
    # Also compile unicore
    cmd2 = f'"{iasl}" -tc "{unicore_dsl}"'
    subprocess.run(cmd2, shell=True, check=True, cwd=p)

print('APIC DSL & AML files generated and compiled successfully!')
