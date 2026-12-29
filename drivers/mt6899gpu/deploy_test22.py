import base64
import os
import paramiko

ssh = paramiko.SSHClient()
ssh.set_missing_host_key_policy(paramiko.AutoAddPolicy())
ssh.connect('<LOCAL_LAN_IP>', 22, 'sshadmin', '1092tver99', timeout=10)
sftp = ssh.open_sftp()

pkg = r'<USER_HOME>\Downloads\ProjectSilicium\Drivers\Package\mt6899gpu'
remote_dir = 'C:/Temp/mt6899gpu22'
ssh.exec_command(f'powershell -NoProfile -Command "New-Item -ItemType Directory -Force -Path \'{remote_dir}\' | Out-Null"')[1].read()

for fn in ['mt6899gpu.sys', 'mt6899gpu.inf', 'mt6899gpu.cat']:
    sftp.put(os.path.join(pkg, fn), f'{remote_dir}/{fn}')
sftp.close()

ps = r"""
$ErrorActionPreference = 'Continue'
Write-Host '=== HOT INSTALL v2.2.0.0 ==='
pnputil /add-driver 'C:\Temp\mt6899gpu22\mt6899gpu.inf' /install
Write-Host '=== RESTART ROOT\MT6899GPU\0000 ==='
pnputil /restart-device 'ROOT\MT6899GPU\0000'
Start-Sleep -Seconds 1
Get-PnpDevice -InstanceId 'ROOT\MT6899GPU\0000' | Select-Object Status, Problem, FriendlyName | Format-List
Get-PnpDeviceProperty -InstanceId 'ROOT\MT6899GPU\0000' -KeyName 'DEVPKEY_Device_DriverVersion','DEVPKEY_Device_DriverInfPath' | Select-Object KeyName, Data | Format-Table -AutoSize

$cs = @'
using System;
using System.Runtime.InteropServices;

public class GpuTest22 {
    [DllImport("kernel32.dll", SetLastError=true, CharSet=CharSet.Ansi)]
    static extern IntPtr CreateFileA(string n, uint a, uint s, IntPtr sa, uint c, uint f, IntPtr t);
    [DllImport("kernel32.dll", SetLastError=true)]
    static extern bool DeviceIoControl(IntPtr h, uint code, byte[] inB, uint inS, byte[] outB, uint outS, out uint ret, IntPtr ov);
    [DllImport("kernel32.dll")]
    static extern bool CloseHandle(IntPtr h);

    static uint CTL(uint fn) { return (0x22u << 16) | (fn << 2); }
    static ulong CsfMove48(byte dst, ulong imm) { return (1UL << 56) | ((ulong)dst << 48) | (imm & 0xFFFFFFFFFFFFUL); }
    static ulong CsfMove32(byte dst, uint imm) { return (2UL << 56) | ((ulong)dst << 48) | imm; }
    static ulong CsfStoreMultiple(byte b, byte a, ushort m, short o) { return (21UL << 56) | ((ulong)b << 48) | ((ulong)a << 40) | ((ulong)m << 16) | (ushort)o; }
    static ulong CsfFlushCache2(byte l2, byte lsc, byte oth, ushort wm, byte sig) { return (36UL << 56) | ((ulong)(sig & 0xF) << 48) | ((ulong)wm << 16) | ((ulong)(oth & 0xF) << 8) | ((ulong)(lsc & 0xF) << 4) | (byte)(l2 & 0xF); }
    static ulong CsfSyncSet64(byte a, byte d, ushort wm) { return (52UL << 56) | ((ulong)a << 40) | ((ulong)d << 32) | ((ulong)wm << 16); }
    static ulong CsfSyncWait64(byte a, byte d, byte c) { return (53UL << 56) | ((ulong)a << 40) | ((ulong)d << 32) | ((ulong)(c & 0xF) << 28); }

    public static int Run() {
        IntPtr h = CreateFileA("\\\\.\\MT6899GPU", 0xC0000000u, 3u, IntPtr.Zero, 3u, 0u, IntPtr.Zero);
        if (h == new IntPtr(-1)) { Console.WriteLine("OPEN_FAIL " + Marshal.GetLastWin32Error()); return 1; }
        uint ret = 0;
        byte[] props = new byte[256];
        if (!DeviceIoControl(h, CTL(0x810), null, 0, props, (uint)props.Length, out ret, IntPtr.Zero)) {
            Console.WriteLine("DEV_QUERY fail " + Marshal.GetLastWin32Error()); CloseHandle(h); return 2;
        }
        Console.WriteLine("DEV_QUERY ok ret={0} GpuId=0x{1:X8} MMUF=0x{2:X8}", ret, BitConverter.ToUInt32(props, 4), BitConverter.ToUInt32(props, 32));

        byte[] oppIn = new byte[8]; byte[] oppOut = new byte[12];
        DeviceIoControl(h, CTL(0x811), oppIn, 8, oppOut, 12, out ret, IntPtr.Zero);
        Console.WriteLine("SET_OPP reply={0} gpu={1} stack={2}", BitConverter.ToInt32(oppOut, 0), BitConverter.ToUInt32(oppOut, 4), BitConverter.ToUInt32(oppOut, 8));

        byte[] vmIn = new byte[4]; byte[] vmOut = new byte[8];
        if (!DeviceIoControl(h, CTL(0x816), vmIn, 4, vmOut, 8, out ret, IntPtr.Zero)) {
            Console.WriteLine("VM_CREATE fail " + Marshal.GetLastWin32Error()); CloseHandle(h); return 3;
        }
        uint vmId = BitConverter.ToUInt32(vmOut, 0);
        Console.WriteLine("VM_CREATE vmId={0} asNum={1}", vmId, BitConverter.ToUInt32(vmOut, 4));

        byte[] boIn = new byte[16];
        Buffer.BlockCopy(BitConverter.GetBytes(65536UL), 0, boIn, 0, 8);
        byte[] boOut = new byte[16];
        if (!DeviceIoControl(h, CTL(0x812), boIn, 16, boOut, 16, out ret, IntPtr.Zero)) {
            Console.WriteLine("BO_CREATE fail " + Marshal.GetLastWin32Error()); CloseHandle(h); return 4;
        }
        uint boH = BitConverter.ToUInt32(boOut, 0);
        byte[] hIn = BitConverter.GetBytes(boH);
        byte[] m1 = new byte[16], m2 = new byte[16];
        if (!DeviceIoControl(h, CTL(0x814), hIn, 4, m1, 16, out ret, IntPtr.Zero) ||
            !DeviceIoControl(h, CTL(0x814), hIn, 4, m2, 16, out ret, IntPtr.Zero)) {
            Console.WriteLine("BO_MAP fail " + Marshal.GetLastWin32Error()); CloseHandle(h); return 5;
        }
        ulong uva = BitConverter.ToUInt64(m1, 0);
        Console.WriteLine("BO_MAP refcount uva1=0x{0:X} uva2=0x{1:X} same={2}", uva, BitConverter.ToUInt64(m2, 0), uva == BitConverter.ToUInt64(m2, 0));
        DeviceIoControl(h, CTL(0x815), hIn, 4, null, 0, out ret, IntPtr.Zero); // unmap #1 -> must stay mapped!

        ulong highVa = 0x00007FFFFFF00000UL;
        byte[] bindIn = new byte[40];
        Buffer.BlockCopy(BitConverter.GetBytes(vmId), 0, bindIn, 0, 4);
        Buffer.BlockCopy(BitConverter.GetBytes(1u), 0, bindIn, 4, 4); // MAP
        Buffer.BlockCopy(BitConverter.GetBytes(boH), 0, bindIn, 8, 4);
        Buffer.BlockCopy(BitConverter.GetBytes(6u), 0, bindIn, 12, 4); // NOEXEC | UNCACHED
        Buffer.BlockCopy(BitConverter.GetBytes(0UL), 0, bindIn, 16, 8);
        Buffer.BlockCopy(BitConverter.GetBytes(highVa), 0, bindIn, 24, 8);
        Buffer.BlockCopy(BitConverter.GetBytes(65536UL), 0, bindIn, 32, 8);
        if (!DeviceIoControl(h, CTL(0x818), bindIn, 40, null, 0, out ret, IntPtr.Zero)) {
            Console.WriteLine("VM_BIND high47 fail " + Marshal.GetLastWin32Error()); CloseHandle(h); return 6;
        }
        Console.WriteLine("VM_BIND high47 VA=0x{0:X} OK", highVa);

        IntPtr p = new IntPtr((long)uva);
        byte[] zeros = new byte[65536];
        Marshal.Copy(zeros, 0, p, 65536);

        ulong s0Va = highVa + 0x0000UL, s1Va = highVa + 0x0100UL, s2Va = highVa + 0x0200UL;
        ulong outVa = highVa + 0x1000UL, sy01Va = highVa + 0x2000UL, sy12Va = highVa + 0x2008UL;

        long[] q2 = {
            (long)CsfMove48(2, sy12Va), (long)CsfMove32(4, 0), (long)CsfMove32(5, 0),
            (long)CsfSyncWait64(2, 4, 1),
            (long)CsfMove48(2, outVa + 16), (long)CsfMove32(4, 0x66666666u), (long)CsfMove32(5, 0x55555555u),
            (long)CsfStoreMultiple(4, 2, 0x3, 0), (long)CsfFlushCache2(3, 3, 2, 0xFFFF, 0)
        };
        long[] q1 = {
            (long)CsfMove48(2, sy01Va), (long)CsfMove32(4, 0), (long)CsfMove32(5, 0),
            (long)CsfSyncWait64(2, 4, 1),
            (long)CsfMove48(2, outVa + 8), (long)CsfMove32(4, 0x44444444u), (long)CsfMove32(5, 0x33333333u),
            (long)CsfStoreMultiple(4, 2, 0x3, 0),
            (long)CsfMove48(2, sy12Va), (long)CsfMove32(4, 1), (long)CsfMove32(5, 0), (long)CsfSyncSet64(2, 4, 0xFFFF)
        };
        long[] q0 = {
            (long)CsfMove48(2, outVa + 0), (long)CsfMove32(4, 0x22222222u), (long)CsfMove32(5, 0x11111111u),
            (long)CsfStoreMultiple(4, 2, 0x3, 0),
            (long)CsfMove48(2, sy01Va), (long)CsfMove32(4, 1), (long)CsfMove32(5, 0), (long)CsfSyncSet64(2, 4, 0xFFFF)
        };
        Marshal.Copy(q0, 0, IntPtr.Add(p, 0x0000), q0.Length);
        Marshal.Copy(q1, 0, IntPtr.Add(p, 0x0100), q1.Length);
        Marshal.Copy(q2, 0, IntPtr.Add(p, 0x0200), q2.Length);
        System.Threading.Thread.MemoryBarrier();

        byte[] gcIn = new byte[40];
        Buffer.BlockCopy(BitConverter.GetBytes(vmId), 0, gcIn, 0, 4);
        Buffer.BlockCopy(BitConverter.GetBytes(3u), 0, gcIn, 4, 4);
        byte[] gcOut = new byte[16];
        if (!DeviceIoControl(h, CTL(0x819), gcIn, 40, gcOut, 16, out ret, IntPtr.Zero)) {
            Console.WriteLine("GROUP_CREATE fail " + Marshal.GetLastWin32Error()); CloseHandle(h); return 7;
        }
        uint gh = BitConverter.ToUInt32(gcOut, 0);
        Console.WriteLine("GROUP_CREATE handle={0} slot={1} qCount={2}", gh, BitConverter.ToUInt32(gcOut, 4), BitConverter.ToUInt32(gcOut, 12));

        // Submit in reverse order: Q2 -> Q1 -> Q0! Must run concurrently!
        byte[] bIn = new byte[16 + 64 * 16];
        Buffer.BlockCopy(BitConverter.GetBytes(gh), 0, bIn, 0, 4);
        Buffer.BlockCopy(BitConverter.GetBytes(3u), 0, bIn, 4, 4);
        Buffer.BlockCopy(BitConverter.GetBytes(3000u), 0, bIn, 12, 4);
        Buffer.BlockCopy(BitConverter.GetBytes(2u), 0, bIn, 16, 4);
        Buffer.BlockCopy(BitConverter.GetBytes((uint)(q2.Length * 8)), 0, bIn, 20, 4);
        Buffer.BlockCopy(BitConverter.GetBytes(s2Va), 0, bIn, 24, 8);
        Buffer.BlockCopy(BitConverter.GetBytes(1u), 0, bIn, 32, 4);
        Buffer.BlockCopy(BitConverter.GetBytes((uint)(q1.Length * 8)), 0, bIn, 36, 4);
        Buffer.BlockCopy(BitConverter.GetBytes(s1Va), 0, bIn, 40, 8);
        Buffer.BlockCopy(BitConverter.GetBytes(0u), 0, bIn, 48, 4);
        Buffer.BlockCopy(BitConverter.GetBytes((uint)(q0.Length * 8)), 0, bIn, 52, 4);
        Buffer.BlockCopy(BitConverter.GetBytes(s0Va), 0, bIn, 56, 8);

        byte[] bOut = new byte[24];
        if (!DeviceIoControl(h, CTL(0x81E), bIn, (uint)bIn.Length, bOut, 24, out ret, IntPtr.Zero)) {
            Console.WriteLine("BATCH fail err={0} fault=0x{1:X8}@0x{2:X}", Marshal.GetLastWin32Error(), BitConverter.ToUInt32(bOut, 12), BitConverter.ToUInt64(bOut, 16));
            CloseHandle(h); return 8;
        }
        System.Threading.Thread.MemoryBarrier();
        long[] outs = new long[3];
        long[] sys = new long[2];
        Marshal.Copy(IntPtr.Add(p, 0x1000), outs, 0, 3);
        Marshal.Copy(IntPtr.Add(p, 0x2000), sys, 0, 2);
        ulong r0 = (ulong)outs[0], r1 = (ulong)outs[1], r2 = (ulong)outs[2];
        ulong elapsed = BitConverter.ToUInt64(bOut, 0);
        uint comp = BitConverter.ToUInt32(bOut, 8);
        uint fault = BitConverter.ToUInt32(bOut, 12);
        bool ok = (r0 == 0x1111111122222222UL && r1 == 0x3333333344444444UL && r2 == 0x5555555566666666UL && sys[0] == 1 && sys[1] == 1 && comp == 3 && fault == 0);
        Console.WriteLine("BATCH_OK={0} completed={1} elapsed={2}us fault=0x{3:X8}", ok, comp, elapsed, fault);
        Console.WriteLine("OUT r0=0x{0:X16} r1=0x{1:X16} r2=0x{2:X16} s01={3} s12={4}", r0, r1, r2, sys[0], sys[1]);

        DeviceIoControl(h, CTL(0x815), hIn, 4, null, 0, out ret, IntPtr.Zero); // unmap #2
        DeviceIoControl(h, CTL(0x81A), BitConverter.GetBytes(gh), 4, null, 0, out ret, IntPtr.Zero);
        DeviceIoControl(h, CTL(0x817), BitConverter.GetBytes(vmId), 4, null, 0, out ret, IntPtr.Zero);
        DeviceIoControl(h, CTL(0x813), hIn, 4, null, 0, out ret, IntPtr.Zero);
        CloseHandle(h);
        return ok ? 0 : 9;
    }
}
'@
Add-Type -TypeDefinition $cs
$rc = [GpuTest22]::Run()
Write-Host ('TEST_RC=' + $rc)
Start-Sleep -Seconds 1
Write-Host '=== TAIL mt6899gpu.log ==='
Get-Content 'C:\Windows\mt6899gpu.log' -Tail 25
"""
enc = base64.b64encode(ps.encode('utf-16le')).decode('ascii')
_, out, err = ssh.exec_command(f'powershell -NoProfile -EncodedCommand {enc}')
print(out.read().decode('utf-8', 'replace'))
e = err.read().decode('utf-8', 'replace')
if e.strip(): print('ERR_LEN:', len(e))
ssh.close()
