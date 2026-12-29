using System.Buffers.Binary;
using System.Runtime.InteropServices;

namespace WdbCore;

public static class WdbProtocol
{
    public const uint Magic = 0x31424457u; // "WDB1" LE
    public const int HeaderSize = 24;
    public const int MaxPayload = 61440; // 60 KB

    public const ushort FlagMore = 0x0001;
    public const ushort FlagEnd = 0x0002;
    public const ushort FlagErr = 0x0004;

    public const ushort CmdPing = 0x0001;
    public const ushort CmdInfo = 0x0002;

    public const ushort CmdExec = 0x0010;
    public const ushort CmdShellStart = 0x0011;
    public const ushort CmdShellStdin = 0x0012;
    public const ushort CmdShellStdout = 0x0013;
    public const ushort CmdShellClose = 0x0014;

    public const ushort CmdDrives = 0x0020;
    public const ushort CmdLs = 0x0021;
    public const ushort CmdStat = 0x0022;
    public const ushort CmdMkdir = 0x0023;
    public const ushort CmdRm = 0x0024;
    public const ushort CmdRename = 0x0025;

    public const ushort CmdPull = 0x0030;
    public const ushort CmdPushBegin = 0x0031;
    public const ushort CmdPushData = 0x0032;
    public const ushort CmdPushEnd = 0x0033;

    public const ushort CmdScreenshot = 0x0040;

    public const ushort CmdUsbMode = 0x0050;
    public const ushort CmdReboot = 0x0051;

    public const ushort RspOk = 0x8000;
    public const ushort RspData = 0x8001;
    public const ushort RspErr = 0x8002;

    private static readonly uint[] CrcTable = BuildCrcTable();

    private static uint[] BuildCrcTable()
    {
        var table = new uint[256];
        for (uint i = 0; i < 256; i++)
        {
            uint c = i;
            for (int b = 0; b < 8; b++)
            {
                c = (c & 1) != 0 ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            table[i] = c;
        }
        return table;
    }

    public static uint Crc32(ReadOnlySpan<byte> data)
    {
        uint crc = 0xFFFFFFFFu;
        foreach (byte b in data)
        {
            crc = CrcTable[(crc ^ b) & 0xFF] ^ (crc >> 8);
        }
        return ~crc;
    }

    public readonly struct Header
    {
        public readonly uint Magic;
        public readonly ushort Cmd;
        public readonly ushort Flags;
        public readonly uint Seq;
        public readonly uint Len;
        public readonly uint Arg0;
        public readonly uint Crc32;

        public Header(ushort cmd, ushort flags, uint seq, uint len, uint arg0, uint crc32)
        {
            Magic = WdbProtocol.Magic;
            Cmd = cmd;
            Flags = flags;
            Seq = seq;
            Len = len;
            Arg0 = arg0;
            Crc32 = crc32;
        }

        public void WriteTo(Span<byte> dst)
        {
            BinaryPrimitives.WriteUInt32LittleEndian(dst[0..4], Magic);
            BinaryPrimitives.WriteUInt16LittleEndian(dst[4..6], Cmd);
            BinaryPrimitives.WriteUInt16LittleEndian(dst[6..8], Flags);
            BinaryPrimitives.WriteUInt32LittleEndian(dst[8..12], Seq);
            BinaryPrimitives.WriteUInt32LittleEndian(dst[12..16], Len);
            BinaryPrimitives.WriteUInt32LittleEndian(dst[16..20], Arg0);
            BinaryPrimitives.WriteUInt32LittleEndian(dst[20..24], Crc32);
        }

        public static Header Parse(ReadOnlySpan<byte> src)
        {
            return new Header(
                BinaryPrimitives.ReadUInt16LittleEndian(src[4..6]),
                BinaryPrimitives.ReadUInt16LittleEndian(src[6..8]),
                BinaryPrimitives.ReadUInt32LittleEndian(src[8..12]),
                BinaryPrimitives.ReadUInt32LittleEndian(src[12..16]),
                BinaryPrimitives.ReadUInt32LittleEndian(src[16..20]),
                BinaryPrimitives.ReadUInt32LittleEndian(src[20..24]));
        }
    }
}
