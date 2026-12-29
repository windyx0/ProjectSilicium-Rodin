import os
import re
import subprocess
import sys


def normalize_win_path(p):
    def repl(m):
        drv = m.group(1).lower()
        rest = m.group(2).replace('\\', '/')
        return f'/mnt/{drv}/{rest}'

    out = re.sub(r'([A-Za-z]):[\\/]([^ \t"\'=]*)', repl, p)
    # Convert relative backslash paths (e.g. ..\src\foo.y, src\foo\bar.c) without breaking flags like -D...
    if not out.startswith('-D') and '\\' in out:
        if out.startswith('-o') and len(out) > 2:
            out = '-o' + out[2:].replace('\\', '/')
        elif out.startswith('--output='):
            out = '--output=' + out[len('--output='):].replace('\\', '/')
        elif out.startswith('--defines='):
            out = '--defines=' + out[len('--defines='):].replace('\\', '/')
        elif not out.startswith('-'):
            out = out.replace('\\', '/')
    return out


def patch_flex_output(outfile):
    if not outfile or not os.path.exists(outfile):
        return
    with open(outfile, 'r', encoding='utf-8', errors='replace') as f:
        data = f.read()

    # Replace stray <unistd.h> includes with <io.h> for MSVC/clang-cl
    data = re.sub(r'#\s*include\s*<unistd\.h>', '#include <io.h>', data)

    shim = (
        '#ifdef _WIN32\n'
        '#include <io.h>\n'
        '#ifndef isatty\n'
        '#define isatty _isatty\n'
        '#endif\n'
        '#ifndef fileno\n'
        '#define fileno _fileno\n'
        '#endif\n'
        '#endif\n'
    )
    if 'WIN32_FLEX_IO_SHIM' not in data:
        data = f'/* WIN32_FLEX_IO_SHIM */\n{shim}' + data

    with open(outfile, 'w', encoding='utf-8', newline='\n') as f:
        f.write(data)


def main():
    if len(sys.argv) < 2:
        sys.stderr.write("Usage: wsl_sys_bridge.py <tool> [args...]\n")
        return 2

    tool = sys.argv[1]
    raw_args = sys.argv[2:]
    is_flex = os.path.basename(tool) == 'flex'
    cwd_wsl = normalize_win_path(os.getcwd())

    outfile_win = None
    wsl_args = []
    i = 0
    while i < len(raw_args):
        a = raw_args[i]
        if is_flex:
            if a == '-o' and i + 1 < len(raw_args):
                outfile_win = raw_args[i + 1]
                wsl_args.append('-o')
                wsl_args.append(normalize_win_path(raw_args[i + 1]))
                i += 2
                continue
            elif a.startswith('-o') and len(a) > 2:
                outfile_win = a[2:]
                wsl_args.append(normalize_win_path(a))
                i += 1
                continue
        wsl_args.append(normalize_win_path(a))
        i += 1

    if is_flex and '--version' not in wsl_args and '--help' not in wsl_args:
        wsl_args = ['--nounistd'] + wsl_args

    cmd = ['wsl.exe', '-d', 'Ubuntu22.04', '--', 'env',
           '--chdir=' + cwd_wsl, tool] + wsl_args
    res = subprocess.run(cmd)

    if res.returncode == 0 and is_flex and outfile_win:
        patch_flex_output(outfile_win)

    return res.returncode


if __name__ == '__main__':
    sys.exit(main())
